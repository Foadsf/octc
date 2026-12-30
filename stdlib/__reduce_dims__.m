function vd = __reduce_dims__ (name, x, dim)
  % Dimensions selected by the DIM, VECDIM or "all" argument of the reduction NAME (sum, sumsq, min ...).
  % A dimension beyond ndims (X) stands for "no reduction".
  if (ischar (dim))
    if (! strcmp (dim, "all"))
      error ("%s: unrecognized optional argument '%s'", name, dim);
    end
    vd = 1:ndims (x);
  elseif (! isnumeric (dim))
    error ("%s: DIM must be a valid dimension", name);
  elseif (isempty (dim))
    vd = ndims (x) + 1;
  else
    vd = fix (double (dim(:).'));
    if (isscalar (vd))
      if (! (vd >= 1))
        error ("%s: invalid dimension DIM = %d", name, vd);
      end
      return;
    end
    k = find (! (vd >= 1), 1);
    if (! isempty (k))
      error ("%s: invalid dimension in VECDIM = %d", name, vd(k));
    end
    s = sort (vd);
    k = find (diff (s) == 0, 1);
    if (! isempty (k))
      error ("%s: duplicate dimension in VECDIM = %d", name, s(k));
    end
  end
end
