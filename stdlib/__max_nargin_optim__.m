function n = __max_nargin_optim__ (fh)
  % (Forge optim) number of declared inputs of FH; Inf when it accepts varargin
  n = nargin (fh);
  if (n < 0)
    n = Inf;
  end
end
