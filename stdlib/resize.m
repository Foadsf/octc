function B = resize (A, varargin)
  % resize (A, m), resize (A, m, n, ...), resize (A, [m n ...]): keep the overlap, zero-fill the rest
  if (nargin < 2)
    print_usage ();
  end
  if (nargin == 2)
    sz = varargin{1};
    if (isscalar (sz))
      sz = [sz sz];
    end
  else
    sz = [varargin{:}];
  end
  sz = double (sz(:)');
  if (iscell (A))
    B = cell (sz);
  elseif (ischar (A))
    B = repmat (char (0), sz);
  elseif (islogical (A))
    B = false (sz);
  elseif (isnumeric (A))
    B = zeros (sz, class (A));
    if (! isreal (A))
      B = complex (B);
    end
  else
    error ("resize: invalid argument");
  end
  nd = max (numel (sz), ndims (A));
  sa = size (A);
  sa(end+1:nd) = 1;
  sz(end+1:nd) = 1;
  lim = min (sa, sz);
  if (any (lim == 0))
    return;
  end
  sub = cell (1, nd);
  for k = 1:nd
    sub{k} = 1:lim(k);
  end
  B(sub{:}) = A(sub{:});
end
