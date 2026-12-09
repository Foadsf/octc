function tf = ishermitian (A, varargin)
  % ISHERMITIAN  True if A equals its conjugate transpose (or minus it, with
  % "skew"), exactly or within a relative infinity-norm tolerance TOL.
  % Non-numeric or non-square input gives false.
  if (nargin < 1)
    print_usage ();
  end
  [skew, tol] = __octc_sym_opts__ ("ishermitian", varargin{:});
  if (! ((isnumeric (A) || islogical (A)) && issquare (A)))
    tf = false;
    return;
  end
  __octc_sym_check__ ("ishermitian", skew, tol);
  tf = __octc_sym_test__ (A, strcmp (skew, "skew"), tol, true);
end
