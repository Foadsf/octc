function [y, x] = csim(u, t, sl, x0)
  // time response: u is "step", "impulse", a vector of samples or a function of time
  [A, B, C, D] = abcd(sl);
  n = size(A, 1); nt = size(t, "*");
  if argn(2) < 4 then x0 = zeros(n, 1); end
  imp = %f;
  if type(u) == 10 then
    if part(u, 1) == "i" then imp = %t; U = zeros(1, nt); x0 = B; else U = ones(1, nt); end
  elseif type(u) == 13 then
    U = zeros(1, nt); for k = 1:nt, U(k) = u(t(k)); end
  else
    U = u;
  end
  x = zeros(n, nt); x(:, 1) = x0;
  if t(1) > 0 then
    if imp then x(:, 1) = expm(A * t(1)) * x0; else E = expm([A, B; zeros(1, n + 1)] * t(1)); x(:, 1) = E(1:n, 1:n) * x0 + E(1:n, n + 1) * U(1); end
  end
  m = size(B, 2); h0 = -1;
  for k = 1:nt-1
    h = t(k + 1) - t(k);
    if abs(h - h0) > 1e-14 * abs(h) then // exact step for an input that is linear in between
      E = expm([A * h, B * h, zeros(n, m); zeros(m, n + m), eye(m, m); zeros(m, n + 2 * m)]);
      F = E(1:n, 1:n); G2 = E(1:n, n+m+1:n+2*m); G1 = E(1:n, n+1:n+m) - G2; h0 = h;
    end
    x(:, k + 1) = F * x(:, k) + G1 * U(:, k) + G2 * U(:, k + 1);
  end
  y = C * x + D * U;
endfunction
