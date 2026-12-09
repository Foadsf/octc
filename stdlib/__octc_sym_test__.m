function tf = __octc_sym_test__ (A, skew, tol, conjugate)
  % Core of issymmetric / ishermitian. A non-square A is never symmetric.
  if (! issquare (A))
    tf = false;
    return;
  end
  if (conjugate)
    At = A';
  else
    At = A.';
  end
  if (skew)
    At = -At;
  end
  if (tol == 0)
    tf = full (all ((A == At)(:)));
    return;
  end
  % a relative test needs floating point; logical (and, for the transpose
  % variant, char) input is promoted to single first
  if (islogical (A) || (! conjugate && ! isnumeric (A)))
    A = single (A);
    At = single (At);
  end
  nx = norm (A, Inf);
  tf = nx == 0 || norm (A - At, Inf) / nx <= tol;
end
