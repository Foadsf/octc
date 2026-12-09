function [L, num] = bwlabel (bw, n)
  % (Forge image) label the connected objects of a 2-D binary image; N = 4 or 8 (default)
  if (nargin < 1 || nargin > 2)
    print_usage ();
  end
  if (ndims (bw) > 2)
    error ("bwlabel: BW must be a 2-D matrix");
  end
  if (nargin < 2)
    n = 8;
  end
  if (! isscalar (n) || ! any (n == [4 6 8]))
    error ("bwlabel: N must be 4, 6, or 8");
  end
  [L, num] = __octc_bwlabeln__ (bw, n);
end
