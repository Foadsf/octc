function [x, f, flag, iter, y] = karmarkar(Aeq, beq, c, x0, rtolf, gam, maxiter, outfun, A, b, lb, ub)
  // linear programming by a primal-dual interior-point method
  n = size(c, "*"); c = c(:); rhs = argn(2);
  if rhs < 9 then A = []; b = []; end
  if rhs < 11 then lb = []; if rhs < 9 then lb = zeros(n, 1); end, end
  if rhs < 12 then ub = []; end
  // standard form: free variables are split, bounds and inequalities get slacks
  if lb == [] then lb = -%inf * ones(n, 1); end
  if ub == [] then ub = %inf * ones(n, 1); end
  lb = lb(:); ub = ub(:); fr = find(lb == -%inf); lo = lb; lo(fr) = 0; I = eye(n, n);
  M = [I, -I(:, fr)]; nv = size(M, 2);
  G = zeros(0, n); h = zeros(0, 1);
  if A <> [] then G = [G; A]; h = [h; b(:)]; end
  k = find(ub < %inf); if k <> [] then G = [G; I(k, :)]; h = [h; ub(k)]; end
  if Aeq == [] then Aeq = zeros(0, n); beq = zeros(0, 1); end
  ng = size(G, 1); ne = size(Aeq, 1);
  S = [Aeq * M, zeros(ne, ng); G * M, eye(ng, ng)]; r = [beq(:) - Aeq * lo; h - G * lo]; q = [M' * c; zeros(ng, 1)];
  N = size(q, "*"); m = size(r, "*");
  z = ones(N, 1) * max(1, norm(r) / (1 + norm(S))); s = ones(N, 1) * max(1, norm(q)); l = zeros(m, 1); flag = 0; iter = 0;
  while iter < 200
    rp = r - S * z; rd = q - S' * l - s; mu = z' * s / N;
    if norm(rp) <= 1e-11 * (1 + norm(r)) & norm(rd) <= 1e-11 * (1 + norm(q)) & mu <= 1e-13 * (1 + abs(q' * z)) then flag = 1; break; end
    if max(abs(z)) > 1e13 then flag = -2; break; end
    if norm(l) > 1e13 then flag = -1; break; end
    d = z ./ s; H = S * diag(d) * S' + 1e-15 * eye(m, m);
    rc = -z .* s; dl = H \ (rp + S * (d .* rd - rc ./ s)); ds = rd - S' * dl; dz = rc ./ s - d .* ds;
    k = find(dz < 0); ap = 1; if k <> [] then ap = min(1, min(-z(k) ./ dz(k))); end
    k = find(ds < 0); ad = 1; if k <> [] then ad = min(1, min(-s(k) ./ ds(k))); end
    sg = ((z + ap * dz)' * (s + ad * ds) / N / mu) ^ 3;
    rc = sg * mu - z .* s - dz .* ds; dl = H \ (rp + S * (d .* rd - rc ./ s)); ds = rd - S' * dl; dz = rc ./ s - d .* ds;
    k = find(dz < 0); ap = 1; if k <> [] then ap = min(1, 0.9995 * min(-z(k) ./ dz(k))); end
    k = find(ds < 0); ad = 1; if k <> [] then ad = min(1, 0.9995 * min(-s(k) ./ ds(k))); end
    z = z + ap * dz; s = s + ad * ds; l = l + ad * dl; iter = iter + 1;
  end
  x = lo + M * z(1:nv); f = c' * x;
  y = struct(); y.ineqlin = []; y.eqlin = -l(1:ne); y.lower = max(s(1:n), 0); y.upper = zeros(n, 1);
  if A <> [] then y.ineqlin = max(-l(ne+1:ne+size(A, 1)), 0); end
  k = find(ub < %inf); if k <> [] then y.upper(k) = max(-l($-size(k, "*")+1:$), 0); end
endfunction
