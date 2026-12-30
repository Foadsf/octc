function vd = __mean_dims__ (x, dim)
  % As __reduce_dims__, with the rules and messages of mean
  if (ischar (dim) && strcmpi (dim, "all"))
    vd = 1:ndims (x);
  elseif (! isnumeric (dim))
    error ("Octave:invalid-fun-call", "Invalid call to mean");
  elseif (isempty (dim) || ! isvector (dim) || any (dim != fix (dim) | dim < 1))
    error ("mean: DIM must be a positive integer scalar or vector");
  else
    vd = double (dim(:).');
    if (numel (unique (vd)) != numel (vd))
      error ("mean: VECDIM must contain non-repeating positive integers");
    end
  end
end
