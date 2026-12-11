function __octc_xlsx_write__ (filename, C, sheet_name)
  % Internal OOXML (.xlsx) writer backed by octc's built-in zip()/unzip().
  % Preserves existing sheets in `filename` when adding or updating `sheet_name`.
  if (nargin < 3 || isempty (sheet_name))
    sheet_name = 'Sheet1';
  end
  sheets = {};
  grids = {};
  if (isfile (filename))
    try
      [~, sheets] = __octc_xlsx_read__ (filename, '__NAMES_ONLY__');
      grids = cell (1, numel (sheets));
      for k = 1:numel (sheets)
        grids{k} = __octc_xlsx_read__ (filename, k);
      end
    catch
      sheets = {};
      grids = {};
    end
  end

  idx = find (strcmp (sheets, sheet_name), 1);
  if (isempty (idx))
    sheets{end + 1} = sheet_name;
    grids{end + 1} = C;
  else
    grids{idx} = C;
  end

  td = tempname ();
  mkdir (td);
  mkdir (fullfile (td, '_rels'));
  mkdir (fullfile (td, 'xl'));
  mkdir (fullfile (td, 'xl', '_rels'));
  mkdir (fullfile (td, 'xl', 'worksheets'));
  cleanup = onCleanup (@() __xw_rmdir (td));

  ns = numel (sheets);

  % [Content_Types].xml
  ct = [ ...
    '<?xml version="1.0" encoding="UTF-8" standalone="yes"?>' ...
    '<Types xmlns="http://schemas.openxmlformats.org/package/2006/content-types">' ...
    '<Default Extension="rels" ContentType="application/vnd.openxmlformats-package.relationships+xml"/>' ...
    '<Default Extension="xml" ContentType="application/xml"/>' ...
    '<Override PartName="/xl/workbook.xml" ContentType="application/vnd.openxmlformats-officedocument.spreadsheetml.sheet.main+xml"/>'];
  for k = 1:ns
    ct = [ct, sprintf('<Override PartName="/xl/worksheets/sheet%d.xml" ContentType="application/vnd.openxmlformats-officedocument.spreadsheetml.worksheet+xml"/>', k)];
  end
  ct = [ct, '</Types>'];
  __xw_write (fullfile (td, '[Content_Types].xml'), ct);

  % _rels/.rels
  rels = [ ...
    '<?xml version="1.0" encoding="UTF-8" standalone="yes"?>' ...
    '<Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships">' ...
    '<Relationship Id="rId1" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/officeDocument" Target="xl/workbook.xml"/>' ...
    '</Relationships>'];
  __xw_write (fullfile (td, '_rels', '.rels'), rels);

  % xl/workbook.xml & xl/_rels/workbook.xml.rels
  wb = [ ...
    '<?xml version="1.0" encoding="UTF-8" standalone="yes"?>' ...
    '<workbook xmlns="http://schemas.openxmlformats.org/spreadsheetml/2006/main" ' ...
    'xmlns:r="http://schemas.openxmlformats.org/officeDocument/2006/relationships"><sheets>'];
  wrels = [ ...
    '<?xml version="1.0" encoding="UTF-8" standalone="yes"?>' ...
    '<Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships">'];
  for k = 1:ns
    wb = [wb, sprintf('<sheet name="%s" sheetId="%d" r:id="rId%d"/>', __xw_esc(sheets{k}), k, k)];
    wrels = [wrels, sprintf('<Relationship Id="rId%d" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/worksheet" Target="worksheets/sheet%d.xml"/>', k, k)];
  end
  wb = [wb, '</sheets></workbook>'];
  wrels = [wrels, '</Relationships>'];
  __xw_write (fullfile (td, 'xl', 'workbook.xml'), wb);
  __xw_write (fullfile (td, 'xl', '_rels', 'workbook.xml.rels'), wrels);

  % xl/worksheets/sheetK.xml
  for k = 1:ns
    G = grids{k};
    [nr, nc] = size (G);
    fid = fopen (fullfile (td, 'xl', 'worksheets', sprintf ('sheet%d.xml', k)), 'w');
    fprintf (fid, '<?xml version="1.0" encoding="UTF-8" standalone="yes"?>');
    fprintf (fid, '<worksheet xmlns="http://schemas.openxmlformats.org/spreadsheetml/2006/main"><sheetData>');
    for r = 1:nr
      fprintf (fid, '<row r="%d">', r);
      for c = 1:nc
        v = G{r, c};
        if (isempty (v)), continue; end
        ref = [__xw_num2col(c), sprintf('%d', r)];
        if (ischar (v))
          fprintf (fid, '<c r="%s" t="inlineStr"><is><t>%s</t></is></c>', ref, __xw_esc (v));
        elseif (islogical (v))
          fprintf (fid, '<c r="%s" t="b"><v>%d</v></c>', ref, double (v(1) ~= 0));
        elseif (isnumeric (v))
          val = double (v(1));
          if (isfinite (val))
            fprintf (fid, '<c r="%s"><v>%.17g</v></c>', ref, val);
          end
        end
      end
      fprintf (fid, '</row>');
    end
    fprintf (fid, '</sheetData></worksheet>');
    fclose (fid);
  end

  out_abs = filename;
  if (~isempty (fileparts (filename)))
    pdir = fileparts (filename);
    if (~isfolder (pdir)), mkdir (pdir); end
  end
  if (isfile (out_abs)), delete (out_abs); end
  zip (out_abs, {'[Content_Types].xml', '_rels', 'xl'}, td);
end

function s = __xw_num2col (n)
  s = '';
  while (n > 0)
    remv = mod (n - 1, 26);
    s = [char(double('A') + remv), s];
    n = floor ((n - 1) / 26);
  end
end

function s = __xw_esc (s)
  s = strrep (s, '&', '&amp;');
  s = strrep (s, '<', '&lt;');
  s = strrep (s, '>', '&gt;');
  s = strrep (s, '"', '&quot;');
  s = strrep (s, '''', '&apos;');
end

function __xw_write (p, txt)
  fid = fopen (p, 'w');
  fwrite (fid, txt);
  fclose (fid);
end

function __xw_rmdir (d)
  if (isfolder (d))
    rmdir (d, 's');
  end
end
