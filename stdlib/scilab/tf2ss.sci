function sl = tf2ss(h)
  // controllable canonical realization of a transfer function (one input, one output)
  if typeof(h) == "state-space" then sl = h; return; end
  if typeof(h) <> "rational" then sl = syslin("c", [], [], [], h); return; end
  if size(h.num, "*") <> 1 then error("tf2ss: octc supports systems with one input and one output"); end
  [r, q] = pdiv(h.num, h.den);
  n = degree(h.den); cd = coeff(h.den); k = cd($); cd = cd / k;
  cn = [coeff(r), zeros(1, n)]; cn = cn(1:n) / k;
  dt = h.dt; if dt == [] then dt = "c"; end
  A = [zeros(n - 1, 1), eye(n - 1, n - 1)]; A = [A; -cd(1:n)];
  B = zeros(n, 1); B(n) = 1;
  sl = syslin(dt, A, B, cn, coeff(q, 0));
endfunction
