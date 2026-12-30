function arg = nthargout (n, varargin)
  % output N of a function call: nthargout (N, FCN, ...), nthargout (N, NTOT, FCN, ...); a cell for several N
  isfcn = @(f) ischar (f) || is_function_handle (f);
  if (nargin > 1 && isfcn (varargin{1}))
    ntot = max (n(:));
    first = 1;
  elseif (nargin > 2 && isfcn (varargin{2}))
    ntot = varargin{1};
    first = 2;
  else
    error ("Octave:invalid-fun-call", ["Invalid call to nthargout.  Correct usage is:\n\n" ...
           " -- ARG = nthargout (N, FCN, ...)\n -- ARG = nthargout (N, NTOT, FCN, ...)"]);
  end
  if (isempty (n) || any (n(:) != fix (n(:)) | n(:) < 1) || any (ntot(:) != fix (ntot(:)) | ntot(:) < 1))
    error ("nthargout: N and NTOT must be positive integers");
  end
  out = cell (1, double (ntot(1)));
  [out{:}] = feval (varargin{first}, varargin{first+1:end});
  if (isscalar (n))
    arg = out{double (n)};
  else
    arg = out(double (n(:).'));
  end
end
