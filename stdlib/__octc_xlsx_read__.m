function [C, sheets] = __octc_xlsx_read__ (filename, sheet_sel)
  % Internal OOXML (.xlsx) reader backed by octc's built-in unzip().
  if (nargin < 2)
    sheet_sel = 1;
  end
  if (~isfile (filename))
    error ('__octc_xlsx_read__: file not found: %s', filename);
  end
  td = tempname ();
  mkdir (td);
  cleanup = onCleanup (@() __xlsx_rmdir (td));
  unzip (filename, td);

  % 1. Parse xl/workbook.xml and xl/_rels/workbook.xml.rels for sheet names & targets
  wb_xml = fileread (fullfile (td, 'xl', 'workbook.xml'));
  sheets = {};
  rids = {};
  tok = regexp (wb_xml, '<sheet\b([^>]*)/?>', 'tokens');
  for k = 1:numel (tok)
    attrs = tok{k}{1};
    nm = regexp (attrs, 'name="([^"]*)"', 'tokens', 'once');
    ri = regexp (attrs, 'r:id="([^"]*)"', 'tokens', 'once');
    if (~isempty (nm))
      sheets{end + 1} = __xlsx_unescape (nm{1});
      if (~isempty (ri))
        rids{end + 1} = ri{1};
      else
        rids{end + 1} = '';
      end
    end
  end

  if (nargout == 2 && ischar (sheet_sel) && strcmp (sheet_sel, '__NAMES_ONLY__'))
    C = {};
    return;
  end

  % Resolve selected sheet index
  sidx = 1;
  if (isnumeric (sheet_sel))
    sidx = double (sheet_sel);
  elseif (ischar (sheet_sel) && ~isempty (sheet_sel))
    hit = find (strcmp (sheets, sheet_sel), 1);
    if (isempty (hit))
      hit = find (strcmpi (sheets, sheet_sel), 1);
    end
    if (isempty (hit))
      error ('__octc_xlsx_read__: sheet "%s" not found in %s', sheet_sel, filename);
    end
    sidx = hit;
  end
  if (sidx < 1 || sidx > numel (sheets))
    error ('__octc_xlsx_read__: sheet index %d out of range (1..%d)', sidx, numel (sheets));
  end

  % Map r:id -> worksheet path
  sheet_rel = sprintf ('worksheets/sheet%d.xml', sidx);
  rels_path = fullfile (td, 'xl', '_rels', 'workbook.xml.rels');
  if (isfile (rels_path) && ~isempty (rids{sidx}))
    rels_xml = fileread (rels_path);
    rtok = regexp (rels_xml, '<Relationship\b([^>]*)/?>', 'tokens');
    for k = 1:numel (rtok)
      a = rtok{k}{1};
      idv = regexp (a, 'Id="([^"]*)"', 'tokens', 'once');
      tgv = regexp (a, 'Target="([^"]*)"', 'tokens', 'once');
      if (~isempty (idv) && ~isempty (tgv) && strcmp (idv{1}, rids{sidx}))
        t = tgv{1};
        if (strncmp (t, '/xl/', 4)), t = t(5:end); end
        if (strncmp (t, '/', 1)), t = t(2:end); end
        sheet_rel = t;
        break;
      end
    end
  end

  % 2. Parse xl/sharedStrings.xml if present
  sst = {};
  sst_path = fullfile (td, 'xl', 'sharedStrings.xml');
  if (isfile (sst_path))
    sst_xml = fileread (sst_path);
    sitok = regexp (sst_xml, '<si\b[^>]*>(.*?)</si>', 'tokens');
    sst = cell (1, numel (sitok));
    for k = 1:numel (sitok)
      parts = regexp (sitok{k}{1}, '<t\b[^>]*>(.*?)</t>', 'tokens');
      s = '';
      for j = 1:numel (parts)
        s = [s, __xlsx_unescape(parts{j}{1})];
      end
      sst{k} = s;
    end
  end

  % 3. Parse worksheet XML cells
  sh_path = fullfile (td, 'xl', sheet_rel);
  if (~isfile (sh_path))
    error ('__octc_xlsx_read__: worksheet file not found: %s', sh_path);
  end
  sh_xml = fileread (sh_path);
  cells = regexp (sh_xml, '<c\b([^>]*)>(.*?)</c>', 'tokens');
  nc = numel (cells);
  if (nc == 0)
    C = {};
    return;
  end

  rr = zeros (nc, 1);
  cc = zeros (nc, 1);
  vals = cell (nc, 1);
  used = 0;
  for k = 1:nc
    attrs = cells{k}{1};
    body = cells{k}{2};
    refm = regexp (attrs, 'r="([A-Za-z]+)([0-9]+)"', 'tokens', 'once');
    if (isempty (refm)), continue; end
    col_i = __xlsx_col2num (refm{1});
    row_i = str2double (refm{2});
    tm = regexp (attrs, 't="([^"]*)"', 'tokens', 'once');
    ctype = '';
    if (~isempty (tm)), ctype = tm{1}; end

    val = [];
    has_val = false;
    if (strcmp (ctype, 's'))
      vm = regexp (body, '<v[^>]*>(.*?)</v>', 'tokens', 'once');
      if (~isempty (vm))
        si = str2double (vm{1}) + 1;
        if (si >= 1 && si <= numel (sst))
          val = sst{si};
        else
          val = '';
        end
        has_val = true;
      end
    elseif (strcmp (ctype, 'inlineStr'))
      parts = regexp (body, '<t\b[^>]*>(.*?)</t>', 'tokens');
      s = '';
      for j = 1:numel (parts)
        s = [s, __xlsx_unescape(parts{j}{1})];
      end
      val = s;
      has_val = true;
    elseif (strcmp (ctype, 'str') || strcmp (ctype, 'e'))
      vm = regexp (body, '<v[^>]*>(.*?)</v>', 'tokens', 'once');
      if (~isempty (vm))
        val = __xlsx_unescape (vm{1});
        has_val = true;
      end
    elseif (strcmp (ctype, 'b'))
      vm = regexp (body, '<v[^>]*>(.*?)</v>', 'tokens', 'once');
      if (~isempty (vm))
        val = logical (str2double (vm{1}));
        has_val = true;
      end
    else
      vm = regexp (body, '<v[^>]*>(.*?)</v>', 'tokens', 'once');
      if (~isempty (vm))
        val = str2double (vm{1});
        has_val = true;
      end
    end
    if (has_val)
      used = used + 1;
      rr(used) = row_i;
      cc(used) = col_i;
      vals{used} = val;
    end
  end

  if (used == 0)
    C = {};
    return;
  end
  rr = rr(1:used);
  cc = cc(1:used);
  maxr = max (rr);
  maxc = max (cc);
  C = cell (maxr, maxc);
  for k = 1:used
    C{rr(k), cc(k)} = vals{k};
  end
end

function n = __xlsx_col2num (s)
  s = upper (s);
  n = 0;
  for k = 1:numel (s)
    n = n * 26 + (double (s(k)) - double ('A') + 1);
  end
end

function s = __xlsx_unescape (s)
  s = strrep (s, '&lt;', '<');
  s = strrep (s, '&gt;', '>');
  s = strrep (s, '&quot;', '"');
  s = strrep (s, '&apos;', '''');
  s = strrep (s, '&amp;', '&');
end

function __xlsx_rmdir (d)
  if (isfolder (d))
    rmdir (d, 's');
  end
end
