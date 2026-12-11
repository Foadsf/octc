function M = readmatrix (filename, varargin)
  % READMATRIX  Read numeric matrix from .xlsx or delimited text file.
  if (nargin < 1 || ~ischar (filename))
    error ('readmatrix: expected a filename');
  end
  C = readcell (filename, varargin{:});
  if (isempty (C))
    M = [];
    return;
  end
  [nr, nc] = size (C);
  M = NaN (nr, nc);
  for r = 1:nr
    for c = 1:nc
      v = C{r, c};
      if (isnumeric (v) && isscalar (v))
        M(r, c) = double (v);
      elseif (islogical (v) && isscalar (v))
        M(r, c) = double (v);
      elseif (ischar (v) && ~isempty (strtrim (v)))
        d = str2double (v);
        if (isfinite (d))
          M(r, c) = d;
        end
      end
    end
  end
  % Drop leading all-NaN header rows (matching MATLAB readmatrix auto-detection)
  first_num = 1;
  while (first_num <= nr && all (isnan (M(first_num, :))))
    first_num = first_num + 1;
  end
  if (first_num > nr)
    M = zeros (0, nc);
  else
    M = M(first_num:end, :);
  end
end
