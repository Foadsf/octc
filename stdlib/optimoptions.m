function opts = optimoptions (solver, varargin)
  % OPTIMOPTIONS  Create or modify optimization options struct (MATLAB-compatible).
  if (nargin < 1)
    error ('optimoptions: expected solver name or existing options struct');
  end
  if (isstruct (solver))
    opts = solver;
  elseif (ischar (solver))
    opts = struct ('SolverName', solver);
  else
    error ('optimoptions: first argument must be a solver name or options struct');
  end
  if (mod (numel (varargin), 2) ~= 0)
    error ('optimoptions: name-value arguments must come in pairs');
  end
  for k = 1:2:numel (varargin)
    nm = varargin{k};
    val = varargin{k + 1};
    if (~ischar (nm))
      error ('optimoptions: option name must be a string');
    end
    opts.(nm) = val;
    % Mirror common MATLAB <-> Octave optimset aliases so callers can read either.
    lnm = lower (nm);
    if (strcmp (lnm, 'maxiterations'))
      opts.MaxIter = val;
    elseif (strcmp (lnm, 'maxiter'))
      opts.MaxIterations = val;
    elseif (strcmp (lnm, 'maxfunctionevaluations'))
      opts.MaxFunEvals = val;
    elseif (strcmp (lnm, 'maxfunevals'))
      opts.MaxFunctionEvaluations = val;
    elseif (strcmp (lnm, 'functiontolerance'))
      opts.TolFun = val;
    elseif (strcmp (lnm, 'tolfun'))
      opts.FunctionTolerance = val;
    elseif (strcmp (lnm, 'steptolerance'))
      opts.TolX = val;
    elseif (strcmp (lnm, 'tolx'))
      opts.StepTolerance = val;
    elseif (strcmp (lnm, 'finitedifferencestepsize'))
      opts.FinDiffRelStep = val;
    elseif (strcmp (lnm, 'findiffrelstep'))
      opts.FiniteDifferenceStepSize = val;
    elseif (strcmp (lnm, 'finitedifferencetype'))
      opts.FinDiffType = val;
    elseif (strcmp (lnm, 'findifftype'))
      opts.FiniteDifferenceType = val;
    elseif (strcmp (lnm, 'specifyobjectivegradient'))
      if (val)
        opts.Jacobian = 'on';
      else
        opts.Jacobian = 'off';
      end
    end
  end
end
