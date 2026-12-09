function __octc_sym_check__ (fn, skew, tol)
  % Validate SKEWOPT and TOL for issymmetric / ishermitian.
  if (! (strcmp (skew, "skew") || strcmp (skew, "nonskew")))
    error ("%s: SKEWOPT must be 'skew' or 'nonskew'", fn);
  end
  if (! (isnumeric (tol) && isscalar (tol) && tol >= 0))
    error ("%s: TOL must be a scalar >= 0", fn);
  end
end
