function m = mad (x, opt, dim)
  % mean (OPT = 0) or median (OPT = 1) absolute deviation along DIM, ignoring NaN
  if (nargin < 1)
    print_usage ();
  end
  if (! (isnumeric (x) || islogical (x)))
    error ("mad: X must be a numeric or logical array");
  end
  if (nargin < 2 || isempty (opt))
    opt = 0;
  elseif (! isscalar (opt) || (opt != 0 && opt != 1))
    error ("mad: OPT must be 0 or 1");
  end
  if (nargin < 3)
    if (isempty (x) && ndims (x) == 2 && all (size (x) == [0, 0]))
      if (isa (x, "single"))
        m = NaN ("single");
      else
        m = NaN;
      end
      return;
    end
    dim = find (size (x) != 1, 1);
    if (isempty (dim))
      dim = 1;
    end
  end
  if (opt == 0)
    m = mean (abs (x - mean (x, dim, "omitnan")), dim, "omitnan");
  else
    m = median (abs (x - median (x, dim, "omitnan")), dim, "omitnan");
  end
end
