function [x, resnorm, residual, exitflag, output, lambda, jacobian] = lsqnonlin (fun, x0, lb, ub, options)
  % LSQNONLIN  Solve bounded nonlinear least-squares problems:
  %   min_{lb <= x <= ub} sum(fun(x).^2)
  % Uses a projected Levenberg-Marquardt / trust-region solver with forward or
  % central finite-difference Jacobians.
  if (nargin < 2)
    error ('lsqnonlin: expected at least (fun, x0)');
  end
  if (ischar (fun))
    fun = str2func (fun);
  end
  x_shape = size (x0);
  x = double (x0(:));
  n = numel (x);

  if (nargin < 3 || isempty (lb))
    lbv = -Inf (n, 1);
  else
    lbv = double (lb(:));
    if (isscalar (lbv)), lbv = repmat (lbv, n, 1); end
  end
  if (nargin < 4 || isempty (ub))
    ubv = Inf (n, 1);
  else
    ubv = double (ub(:));
    if (isscalar (ubv)), ubv = repmat (ubv, n, 1); end
  end
  if (nargin < 5 || isempty (options))
    options = struct ();
  end

  % Parse options (supporting both Octave optimset and MATLAB optimoptions names)
  maxIter   = __lsq_opt (options, {'MaxIter', 'MaxIterations'}, 400);
  maxFunEv  = __lsq_opt (options, {'MaxFunEvals', 'MaxFunctionEvaluations'}, max (100 * n, 2000));
  tolFun    = __lsq_opt (options, {'TolFun', 'FunctionTolerance'}, 1e-6);
  tolX      = __lsq_opt (options, {'TolX', 'StepTolerance'}, 1e-6);
  tolOpt    = __lsq_opt (options, {'OptimalityTolerance'}, 1e-6);
  fdType    = __lsq_opt (options, {'FinDiffType', 'FiniteDifferenceType'}, 'forward');
  fdStep    = __lsq_opt (options, {'FinDiffRelStep', 'FiniteDifferenceStepSize'}, []);
  useJac    = false;
  jacOpt    = __lsq_opt (options, {'Jacobian', 'SpecifyObjectiveGradient'}, 'off');
  if (ischar (jacOpt))
    useJac = strcmpi (jacOpt, 'on');
  elseif (islogical (jacOpt) || isnumeric (jacOpt))
    useJac = logical (jacOpt);
  end
  central   = ischar (fdType) && strcmpi (fdType, 'central');
  if (isempty (fdStep))
    if (central)
      fdStep = eps^(1/3);
    else
      fdStep = sqrt (eps);
    end
  end

  % Project initial point into [lb, ub]
  x = min (max (x, lbv), ubv);

  fevals = 0;
  if (useJac)
    [r, J] = fun (reshape (x, x_shape));
    fevals = fevals + 1;
    r = double (r(:));
    J = double (J);
  else
    r = double (feval (fun, reshape (x, x_shape)));
    r = r(:);
    fevals = fevals + 1;
    [J, fe] = __lsq_fdjac (fun, x, x_shape, r, lbv, ubv, fdStep, central);
    fevals = fevals + fe;
  end

  fval = 0.5 * sum (r.^2);
  mu = 1e-3;
  iter = 0;
  exitflag = 0;
  msg = 'Maximum number of iterations reached';

  while (iter < maxIter && fevals < maxFunEv)
    g = J.' * r;
    % Projected gradient infinity norm (KKT first-order optimality)
    pg = x - min (max (x - g, lbv), ubv);
    optNorm = max (abs (pg));
    if (isempty (optNorm)), optNorm = 0; end
    if (optNorm <= tolOpt)
      exitflag = 1;
      msg = 'First-order optimality less than tolerance';
      break;
    end

    H = J.' * J;
    diagH = diag (H);
    scale = max (diagH, 1.0);

    accepted = false;
    stepNorm = 0;
    df = 0;

    for tries = 1:25
      A = H + mu * diag (scale);
      % Solve damped normal equations; fall back to pinv if ill-conditioned
      dx = -(A \ g);
      if (any (~isfinite (dx)))
        dx = -(pinv (A) * g);
      end
      if (any (~isfinite (dx)))
        mu = mu * 10;
        continue;
      end

      % Projected trial step onto [lb, ub]
      x_try = min (max (x + dx, lbv), ubv);
      s = x_try - x;
      stepNorm = norm (s);
      if (stepNorm == 0)
        % Try a small projected steepest-descent step if Newton step pointed into active bound
        alpha = 1.0 / (mu * max (scale) + norm (g) + 1e-12);
        x_try = min (max (x - alpha * g, lbv), ubv);
        s = x_try - x;
        stepNorm = norm (s);
        if (stepNorm == 0)
          exitflag = 4;
          msg = 'Step size zero on active bounds';
          accepted = false;
          break;
        end
      end

      r_try = double (feval (fun, reshape (x_try, x_shape)));
      r_try = r_try(:);
      fevals = fevals + 1;
      f_try = 0.5 * sum (r_try.^2);

      if (isfinite (f_try) && f_try < fval)
        df = fval - f_try;
        pred = -(g.' * s + 0.5 * (s.' * (H * s)));
        rho = 1.0;
        if (pred > 0)
          rho = df / pred;
        end
        x = x_try;
        r = r_try;
        fval = f_try;
        if (rho > 0.75)
          mu = max (mu * 0.3, 1e-12);
        elseif (rho < 0.25)
          mu = min (mu * 2.0, 1e12);
        end
        accepted = true;
        break;
      else
        % Backtracking along projected step if close to bounds, else increase damping
        mu = mu * 5.0;
        if (mu > 1e14)
          break;
        end
      end
      if (fevals >= maxFunEv)
        break;
      end
    end

    iter = iter + 1;

    if (~accepted)
      if (stepNorm <= tolX * (1 + norm (x)))
        exitflag = 4;
        msg = 'Step size smaller than TolX';
      else
        exitflag = 3;
        msg = 'Change in residual smaller than TolFun';
      end
      break;
    end

    if (stepNorm <= tolX * (1 + norm (x)))
      exitflag = 2;
      msg = 'Step size smaller than TolX';
      break;
    end
    if (df <= tolFun * (1 + fval))
      exitflag = 3;
      msg = 'Change in residual smaller than TolFun';
      break;
    end

    if (fevals >= maxFunEv)
      exitflag = 0;
      msg = 'Maximum number of function evaluations reached';
      break;
    end

    % Recompute Jacobian at new point
    if (useJac)
      [r, J] = fun (reshape (x, x_shape));
      fevals = fevals + 1;
      r = double (r(:));
      J = double (J);
    else
      [J, fe] = __lsq_fdjac (fun, x, x_shape, r, lbv, ubv, fdStep, central);
      fevals = fevals + fe;
    end
  end

  x = reshape (x, x_shape);
  resnorm = sum (r.^2);
  residual = r;
  g_end = J.' * r;
  pg_end = x(:) - min (max (x(:) - g_end, lbv), ubv);
  opt_end = max (abs (pg_end));
  if (isempty (opt_end)), opt_end = 0; end

  output = struct ( ...
    'niter', iter, ...
    'iterations', iter, ...
    'funcCount', fevals, ...
    'firstorderopt', opt_end, ...
    'algorithm', 'trust-region-lm', ...
    'message', msg);

  if (nargout >= 6)
    lam_lo = zeros (x_shape);
    lam_hi = zeros (x_shape);
    tolb = 1e-8;
    at_lo = (x(:) <= lbv + tolb) & (g_end > 0);
    at_hi = (x(:) >= ubv - tolb) & (g_end < 0);
    lam_lo(at_lo) = g_end(at_lo);
    lam_hi(at_hi) = -g_end(at_hi);
    lambda = struct ('lower', lam_lo, 'upper', lam_hi);
  end
  if (nargout >= 7)
    jacobian = J;
  end
end

function v = __lsq_opt (opts, names, def)
  v = def;
  if (~isstruct (opts))
    return;
  end
  fns = fieldnames (opts);
  for i = 1:numel (names)
    nm = names{i};
    for j = 1:numel (fns)
      if (strcmpi (fns{j}, nm))
        val = opts.(fns{j});
        if (~isempty (val))
          v = val;
          return;
        end
      end
    end
  end
end

function [J, fe] = __lsq_fdjac (fun, x, x_shape, r0, lb, ub, step, central)
  n = numel (x);
  m = numel (r0);
  J = zeros (m, n);
  fe = 0;
  for j = 1:n
    h = step * max (abs (x(j)), 1.0);
    if (isscalar (step) == false && numel (step) >= j)
      h = step(j) * max (abs (x(j)), 1.0);
    end
    if (central)
      xp = x; xm = x;
      hi_ok = (x(j) + h <= ub(j));
      lo_ok = (x(j) - h >= lb(j));
      if (hi_ok && lo_ok)
        xp(j) = x(j) + h;
        xm(j) = x(j) - h;
        rp = double (feval (fun, reshape (xp, x_shape))); rp = rp(:);
        rm = double (feval (fun, reshape (xm, x_shape))); rm = rm(:);
        fe = fe + 2;
        J(:, j) = (rp - rm) / (2 * h);
      elseif (hi_ok)
        xp(j) = x(j) + h;
        rp = double (feval (fun, reshape (xp, x_shape))); rp = rp(:);
        fe = fe + 1;
        J(:, j) = (rp - r0) / h;
      elseif (lo_ok)
        xm(j) = x(j) - h;
        rm = double (feval (fun, reshape (xm, x_shape))); rm = rm(:);
        fe = fe + 1;
        J(:, j) = (r0 - rm) / h;
      end
    else
      % Forward difference, flipping sign if at upper bound
      hj = h;
      if (x(j) + hj > ub(j) && x(j) - hj >= lb(j))
        hj = -h;
      elseif (x(j) + hj > ub(j))
        hj = ub(j) - x(j);
      end
      if (hj == 0)
        continue;
      end
      xp = x;
      xp(j) = x(j) + hj;
      rp = double (feval (fun, reshape (xp, x_shape))); rp = rp(:);
      fe = fe + 1;
      J(:, j) = (rp - r0) / hj;
    end
  end
end
