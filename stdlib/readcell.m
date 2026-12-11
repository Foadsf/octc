function C = readcell (filename, varargin)
  % READCELL  Read spreadsheet (.xlsx) or delimited text file into a cell array.
  if (nargin < 1 || ~ischar (filename))
    error ('readcell: expected a filename');
  end
  sheet = 1;
  delim = '';
  range_str = '';
  for k = 1:2:numel (varargin)
    if (k + 1 > numel (varargin)), break; end
    nm = lower (varargin{k});
    val = varargin{k + 1};
    if (strcmp (nm, 'sheet'))
      sheet = val;
    elseif (strcmp (nm, 'delimiter'))
      delim = val;
    elseif (strcmp (nm, 'range'))
      range_str = val;
    end
  end

  [~, ~, ext] = fileparts (filename);
  if (strcmpi (ext, '.xlsx'))
    C = __octc_xlsx_read__ (filename, sheet);
  else
    txt = fileread (filename);
    lines = strsplit (strrep (txt, sprintf ('\r\n'), sprintf ('\n')), sprintf ('\n'));
    while (~isempty (lines) && isempty (lines{end}))
      lines(end) = [];
    end
    if (isempty (lines))
      C = {};
      return;
    end
    if (isempty (delim))
      if (~isempty (strfind (lines{1}, ';')))
        delim = ';';
      elseif (~isempty (strfind (lines{1}, sprintf ('\t'))))
        delim = sprintf ('\t');
      else
        delim = ',';
      end
    end
    rows = cell (numel (lines), 1);
    maxc = 0;
    for r = 1:numel (lines)
      toks = strsplit (lines{r}, delim, 'CollapseDelimiters', false);
      rows{r} = toks;
      if (numel (toks) > maxc), maxc = numel (toks); end
    end
    C = cell (numel (lines), maxc);
    for r = 1:numel (lines)
      toks = rows{r};
      for c = 1:numel (toks)
        s = strtrim (toks{c});
        if (numel (s) >= 2 && ((s(1) == '"' && s(end) == '"') || (s(1) == '''' && s(end) == '''')))
          s = s(2:end-1);
        end
        v = str2double (s);
        if (~isempty (s) && isfinite (v))
          C{r, c} = v;
        else
          C{r, c} = s;
        end
      end
    end
  end

  if (~isempty (range_str) && ~isempty (C))
    [r1, c1, r2, c2] = __rc_parse_range (range_str, size (C, 1), size (C, 2));
    C = C(r1:r2, c1:c2);
  end
end

function [r1, c1, r2, c2] = __rc_parse_range (rng, maxr, maxc)
  parts = strsplit (rng, ':');
  [r1, c1] = __rc_cellref (parts{1}, 1, 1);
  if (numel (parts) >= 2)
    [r2, c2] = __rc_cellref (parts{2}, maxr, maxc);
  else
    r2 = maxr;
    c2 = maxc;
  end
  r1 = max (1, min (r1, maxr));
  c1 = max (1, min (c1, maxc));
  r2 = max (r1, min (r2, maxr));
  c2 = max (c1, min (c2, maxc));
end

function [r, c] = __rc_cellref (s, defr, defc)
  s = strtrim (s);
  m = regexp (s, '^([A-Za-z]+)([0-9]+)$', 'tokens', 'once');
  if (~isempty (m))
    col_s = upper (m{1});
    c = 0;
    for k = 1:numel (col_s)
      c = c * 26 + (double (col_s(k)) - double ('A') + 1);
    end
    r = str2double (m{2});
  else
    r = defr;
    c = defc;
  end
end
