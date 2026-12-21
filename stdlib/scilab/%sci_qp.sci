function [x, lam, ok, it] = %sci_qp(Q, c, A, b, me)
  // min x'*Q*x/2 + c'*x with A(1:me,:)*x = b, A*x <= b elsewhere: dual active-set method
  n = size(c, "*"); m = size(b, "*"); ok = %t; it = 0;
  Qi = inv(Q); x = -Qi * c; act = []; u = []; sgn = ones(m, 1); tol = 1e-12 * (1 + max(abs([b; 1])));
  while %t
    it = it + 1; if it > 100 * (m + 1) then ok = %f; break; end
    r = A * x - b; p = 0; worst = tol * 100;
    for i = 1:m
      if find(act == i) == [] then
        if i <= me & abs(r(i)) > tol then p = i; break; end
        if i > me & r(i) > worst then worst = r(i); p = i; end
      end
    end
    if p == 0 then break; end
    if p <= me & r(p) < 0 then sgn(p) = -1; end
    a = sgn(p) * A(p, :)'; up = 0;
    while %t
      if act == [] then z = Qi * a; w = []; else
        N = diag(sgn(act)) * A(act, :); w = (N * Qi * N') \ (N * Qi * a); z = Qi * (a - N' * w);
      end
      t1 = %inf; l = 0;
      for k = 1:size(act, "*"), if act(k) > me & w(k) > 1e-14 then if u(k) / w(k) < t1 then t1 = u(k) / w(k); l = k; end, end, end
      za = z' * a; s = sgn(p) * (A(p, :) * x - b(p));
      if za > 1e-13 * (1 + norm(a) ^ 2) then t2 = s / za; else t2 = %inf; end
      t = min(t1, t2);
      if t == %inf then ok = %f; break; end
      if t2 < %inf then x = x - t * z; end
      if act <> [] then u = u - t * w; end
      up = up + t;
      if t == t2 then act($ + 1) = p; u($ + 1) = up; act = act(:); u = u(:); break; end
      act(l) = []; u(l) = [];
    end
    if ~ok then break; end
  end
  lam = zeros(m, 1); for k = 1:size(act, "*"), lam(act(k)) = sgn(act(k)) * u(k); end
endfunction
