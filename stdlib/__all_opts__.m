function names = __all_opts__ (varargin)
  % Option names known to optimset/optimget. Starts with the options of Octave's own optimizers;
  % __all_opts__ ("fname", ...) adds the fields of fname ("defaults"), as packages do at load time.
  persistent saved = {"AllowSemidefinite", "AutoScaling", "ComplexEqn", "Display", "FinDiffType", ...
                      "FunValCheck", "GradObj", "Jacobian", "MaxFunEvals", "MaxIter", "OutputFcn", ...
                      "TolFun", "TolX", "TypicalX", "Updating"};
  persistent busy = false;
  if (busy)
    names = {};
    return;
  end
  if (nargin == 0)
    names = saved;
    return;
  end
  busy = true;
  names = saved;
  for i = 1:nargin
    try
      o = optimset (varargin{i});
      names = [names, fieldnames(o).'];
    catch
      warning (lasterr ());
    end
  end
  names = unique (names);
  [low, idx] = unique (lower (names));
  if (numel (low) < numel (names))
    busy = false;
    error ("__all_opts__: duplicate options with inconsistent case");
  end
  names = names(idx);
  saved = names;
  busy = false;
end
