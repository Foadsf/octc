function writetable (T, filename, varargin)
  % WRITETABLE  Write a table object to a .csv/.txt or multi-sheet .xlsx file.
  if (nargin < 2)
    error ('writetable: expected (T, filename, ...)');
  end
  sheet = 'Sheet1';
  write_rn = false;
  delim = ',';
  for k = 1:2:numel (varargin)
    if (k + 1 > numel (varargin)), break; end
    nm = lower (varargin{k});
    val = varargin{k + 1};
    if (strcmp (nm, 'sheet'))
      sheet = val;
    elseif (strcmp (nm, 'writerownames'))
      write_rn = logical (val);
    elseif (strcmp (nm, 'delimiter'))
      delim = val;
    end
  end

  [nr, nc] = size (T);
  vn = T.Properties.VariableNames;
  rn = T.Properties.RowNames;
  if (write_rn && isempty (rn))
    write_rn = false;
  end

  col_off = double (write_rn);
  C = cell (nr + 1, nc + col_off);
  if (write_rn)
    C{1, 1} = 'Row';
    for r = 1:nr
      C{r + 1, 1} = rn{r};
    end
  end
  for c = 1:nc
    C{1, c + col_off} = vn{c};
    col = T.Data{c};
    for r = 1:nr
      if (iscell (col))
        C{r + 1, c + col_off} = col{r};
      else
        C{r + 1, c + col_off} = col(r);
      end
    end
  end

  [~, ~, ext] = fileparts (filename);
  if (strcmpi (ext, '.xlsx'))
    __octc_xlsx_write__ (filename, C, sheet);
  else
    fid = fopen (filename, 'w');
    if (fid < 0)
      error ('writetable: cannot open %s for writing', filename);
    end
    for r = 1:size (C, 1)
      for c = 1:size (C, 2)
        if (c > 1), fprintf (fid, '%s', delim); end
        v = C{r, c};
        if (ischar (v))
          if (~isempty (strfind (v, delim)) || ~isempty (strfind (v, '"')))
            fprintf (fid, '"%s"', strrep (v, '"', '""'));
          else
            fprintf (fid, '%s', v);
          end
        elseif (isnumeric (v) || islogical (v))
          fprintf (fid, '%.15g', double (v));
        end
      end
      fprintf (fid, '\n');
    end
    fclose (fid);
  end
end
