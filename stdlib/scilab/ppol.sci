function K = ppol(A, B, pol)
  // state feedback with eigenvalues of A - B * K at pol (one input, Ackermann's formula)
  if size(B, 2) <> 1 then error("ppol: octc supports systems with one input"); end
  n = size(A, 1); p = real(coeff(poly(pol, "s"))); M = zeros(n, n); Q = eye(n, n);
  for k = 1:n+1, M = M + p(k) * Q; Q = Q * A; end
  e = zeros(1, n); e(n) = 1;
  K = (e / cont_mat(A, B)) * M;
endfunction
