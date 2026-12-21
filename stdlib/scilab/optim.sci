function [fopt, xopt, gopt] = optim(costf, varargin)
  // [fopt, xopt] = optim(costf, [ "b", binf, bsup, ] x0 [, algorithm, ...]): quasi-Newton (BFGS), with bounds by projection
  // costf: [f, g, ind] = costf(x, ind), or list(costf, arguments...)
  binf = []; bsup = []; k = 1;
  if type(varargin(1)) == 10 then binf = varargin(2); bsup = varargin(3); k = 4; end
  x0 = varargin(k);
  x = x0(:); n = size(x, 1);
  if binf <> [] then x = max(min(x, bsup(:)), binf(:)); end
  [f, g] = %sci_cost(costf, matrix(x, size(x0)));
  H = eye(n, n);
  for it = 1:1000
    d = -(H * g);
    if binf <> [] then // variables held at a bound stay there
      a = (x <= binf(:) & g > 0) | (x >= bsup(:) & g < 0);
      d(a) = 0;
      if and(a) then break; end
    end
    s = g' * d;
    if s >= 0 then H = eye(n, n); d = -g; if binf <> [] then d(a) = 0; end; s = g' * d; end
    if norm(d) == 0 | abs(s) < 1e-30 then break; end
    t = 1; ok = %f;
    if it == 1 then t = min(1, 1 / norm(g)); end
    while t > 1e-16
      xn = x + t * d;
      if binf <> [] then xn = max(min(xn, bsup(:)), binf(:)); end
      [fn, gn] = %sci_cost(costf, matrix(xn, size(x0)));
      if ~isnan(fn) & fn <= f + 1e-4 * (g' * (xn - x)) then ok = %t; break; end
      t = t / 2;
    end
    if ~ok then break; end
    if t == 1 | it == 1 then // the slope is still steep: try longer steps
      while gn' * d < 0.9 * s & t < 1e6
        xt = x + 2 * t * d;
        if binf <> [] then xt = max(min(xt, bsup(:)), binf(:)); end
        [ft, gt] = %sci_cost(costf, matrix(xt, size(x0)));
        if isnan(ft) | ft >= fn then break; end
        t = 2 * t; xn = xt; fn = ft; gn = gt;
      end
    end
    p = xn - x; y = gn - g; df = f - fn;
    x = xn; f = fn; g = gn;
    if y' * p > 1e-300 then
      r = 1 / (y' * p);
      if it == 1 then H = (y' * p) / (y' * y) * eye(n, n); end
      V = eye(n, n) - r * p * y';
      H = V * H * V' + r * p * p';
    end
    if norm(g) < 1e-14 | norm(p) <= 1e-16 * max(1, norm(x)) then break; end
  end
  fopt = f; xopt = matrix(x, size(x0)); gopt = matrix(g, size(x0));
endfunction
