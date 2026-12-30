function C = mat2cell (A, varargin)
  % split A into a cell array of blocks; the k-th vector gives the block sizes along dimension k
  if (is_dq_string (A))
    A = reshape (A, size (A));  % the pieces count as '...' strings, as in Octave
  end
  if (nargin < 2)
    print_usage ();
  end
  nd = max (numel (varargin), ndims (A));
  d = cell (1, nd);
  for k = 1:nd
    if (k <= numel (varargin))
      d{k} = double (varargin{k}(:)');
    else
      d{k} = size (A, k);
    end
    if (sum (d{k}) != size (A, k))
      error ("mat2cell: dimension vectors must add up to the size of A along dimension %d (%d != %d)", ...
             k, sum (d{k}), size (A, k));
    end
  end
  cnt = cellfun (@numel, d);
  if (nd == 1)
    cnt = [cnt 1];
  end
  C = cell (cnt);
  off = cell (1, nd);
  for k = 1:nd
    off{k} = [0, cumsum(d{k})];
  end
  sub = cell (1, nd);
  pos = cell (1, nd);
  for e = 1:numel (C)
    [pos{:}] = ind2sub (cnt, e);
    for k = 1:nd
      p = pos{k};
      sub{k} = off{k}(p) + 1 : off{k}(p + 1);
    end
    C{e} = A(sub{:});
  end
end
