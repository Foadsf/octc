function [X1, X2] = riccati(A, B, C, dom, typ)
  // stabilizing solution of A'*X + X*A - X*B*X + C = 0, or of the discrete equation
  n = size(A, 1);
  if part(dom, 1) == "c" then
    [V, D] = spec([A, -B; -C, -A']); d = diag(D); [s, k] = gsort(real(d), "g", "i");
  else
    Ai = inv(A'); [V, D] = spec([A + B * Ai * C, -B * Ai; -Ai * C, Ai]); d = diag(D); [s, k] = gsort(abs(d), "g", "i");
  end
  V = V(:, k(1:n)); X1 = V(1:n, :); X2 = V(n+1:$, :);
  if argn(1) < 2 then X1 = real(X2 / X1); X1 = (X1 + X1') / 2; end
endfunction
