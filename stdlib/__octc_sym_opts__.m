function [skew, tol] = __octc_sym_opts__ (fn, varargin)
  % Option parsing shared by issymmetric and ishermitian: (A), (A, TOL),
  % (A, SKEWOPT) or (A, SKEWOPT, TOL).
  skew = "nonskew";
  tol = 0;
  if (numel (varargin) == 1)
    if (isnumeric (varargin{1}))
      tol = varargin{1};
    elseif (ischar (varargin{1}))
      skew = varargin{1};
    else
      error ("%s: second argument must be a non-negative scalar TOL, or one of the strings: 'skew' / 'nonskew'", fn);
    end
  elseif (numel (varargin) >= 2)
    skew = varargin{1};
    tol = varargin{2};
  end
end
