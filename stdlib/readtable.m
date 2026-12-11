function T = readtable (filename, varargin)
  % READTABLE  Read .xlsx or delimited text file into a table object.
  if (nargin < 1 || ~ischar (filename))
    error ('readtable: expected a filename');
  end
  C = readcell (filename, varargin{:});
  if (isempty (C))
    T = table ();
    return;
  end
  [nr, nc] = size (C);
  % Detect header row (first row with any string cell)
  has_hdr = false;
  for c = 1:nc
    if (ischar (C{1, c}) && ~isempty (strtrim (C{1, c})))
      has_hdr = true;
      break;
    end
  end
  varnames = cell (1, nc);
  if (has_hdr)
    for c = 1:nc
      h = C{1, c};
      if (ischar (h) && ~isempty (strtrim (h)))
        varnames{c} = __rt_make_varname (h, c);
      else
        varnames{c} = sprintf ('Var%d', c);
      end
    end
    r0 = 2;
  else
    for c = 1:nc
      varnames{c} = sprintf ('Var%d', c);
    end
    r0 = 1;
  end

  nrows = max (0, nr - r0 + 1);
  cols = cell (1, nc);
  for c = 1:nc
    all_num = true;
    numv = NaN (nrows, 1);
    for i = 1:nrows
      v = C{r0 + i - 1, c};
      if (isempty (v))
        numv(i) = NaN;
      elseif (isnumeric (v) && isscalar (v))
        numv(i) = double (v);
      elseif (islogical (v) && isscalar (v))
        numv(i) = double (v);
      elseif (ischar (v))
        d = str2double (v);
        if (isfinite (d))
          numv(i) = d;
        else
          all_num = false;
          break;
        end
      else
        all_num = false;
        break;
      end
    end
    if (all_num)
      cols{c} = numv;
    else
      colc = cell (nrows, 1);
      for i = 1:nrows
        v = C{r0 + i - 1, c};
        if (isempty (v))
          colc{i} = '';
        elseif (ischar (v))
          colc{i} = v;
        else
          colc{i} = num2str (v);
        end
      end
      cols{c} = colc;
    end
  end

  T = table (cols{:}, 'VariableNames', varnames);
end

function s = __rt_make_varname (raw, col_idx)
  % Sanitize header like MATLAB matlab.lang.makeValidName (e.g. 'Time (sec)' -> 'Time_sec_')
  s = strtrim (raw);
  out = '';
  prev_us = false;
  for k = 1:numel (s)
    ch = s(k);
    is_ok = (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9') || ch == '_';
    if (is_ok)
      out(end + 1) = ch;
      prev_us = (ch == '_');
    else
      if (~prev_us)
        out(end + 1) = '_';
        prev_us = true;
      end
    end
  end
  if (isempty (out))
    s = sprintf ('Var%d', col_idx);
    return;
  end
  if (out(1) >= '0' && out(1) <= '9')
    out = ['x', out];
  end
  s = out;
end
