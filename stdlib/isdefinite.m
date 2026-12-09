function tf = isdefinite (A, tol)
  % ISDEFINITE  True if A is Hermitian (within TOL) and A - TOL*I has a
  % Cholesky factor. Default TOL = 100 * eps (class (A)) * norm (A, "fro").
  if (nargin < 1)
    print_usage ();
  end
  tf = false;
  if (! isnumeric (A))
    return;
  end
  if (! isfloat (A))
    A = double (A);
  end
  if (nargin < 2)
    tol = 100 * eps (class (A)) * norm (A, "fro");
  elseif (! (isnumeric (tol) && isscalar (tol) && tol >= 0))
    error ("isdefinite: TOL must be a scalar >= 0");
  end
  if (ishermitian (A, tol))
    [~, p] = chol (A - tol * eye (rows (A)));
    tf = (p == 0);
  end
end
