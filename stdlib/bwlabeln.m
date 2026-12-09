function [L, num] = bwlabeln (bw, conn)
  % (Forge image) label the connected objects of an N-D binary image
  if (nargin < 1 || nargin > 2)
    print_usage ();
  end
  if (nargin < 2)
    conn = 0;
  end
  [L, num] = __octc_bwlabeln__ (bw, conn);
end
