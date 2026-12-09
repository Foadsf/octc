function tf = issymmetric (A, varargin)
  % ISSYMMETRIC  True if A equals its transpose (or minus it, with "skew"),
  % exactly or within a relative infinity-norm tolerance TOL.
  if (nargin < 1)
    print_usage ();
  end
  [skew, tol] = __octc_sym_opts__ ("issymmetric", varargin{:});
  if (! (isnumeric (A) || islogical (A) || ischar (A)))
    error ("issymmetric: A must be a numeric, logical, or character matrix");
  end
  __octc_sym_check__ ("issymmetric", skew, tol);
  tf = __octc_sym_test__ (A, strcmp (skew, "skew"), tol, false);
end
