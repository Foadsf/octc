% sparse A\b: symmetric positive definite (Cholesky), indefinite fallback, structure edge cases
function sparse_chol()
  ok = @(A, x, b) norm(A * x - b, 1) <= 1e-9 * max(1, norm(b, 1));
  % 3-D 7-point Laplacian plus shift (SPD, large enough for the reordering)
  n1 = 14; e = ones(n1, 1);
  T = spdiags([-e 2*e -e], -1:1, n1, n1); I = speye(n1);
  A = kron(kron(T, I), I) + kron(kron(I, T), I) + kron(kron(I, I), T) + 0.01 * speye(n1^3);
  b = (1:n1^3)' / n1^3;
  x = A \ b;
  printf('laplace3d %d %d\n', ok(A, x, b), size(x, 1));
  % several right-hand sides
  B = [b, cos(b), ones(size(b))];
  X = A \ B;
  printf('multi-rhs %d %d\n', ok(A, X(:, 2), B(:, 2)), size(X, 2));
  % symmetric, positive diagonal, indefinite -> LU fallback
  S = sparse([4 1 0 0; 1 0.1 3 0; 0 3 2 1; 0 0 1 5]);
  y = S \ [1; 2; 3; 4];
  printf('indefinite %d\n', ok(S, y, [1; 2; 3; 4]));
  % diagonal and block-diagonal (disconnected graph)
  D = spdiags((1:600)', 0, 600, 600);
  printf('diagonal %d\n', ok(D, D \ ones(600, 1), ones(600, 1)));
  K = blkdiag(A(1:300, 1:300), speye(400) * 3, A(1:500, 1:500));
  c = sin((1:1200)');
  printf('blocks %d\n', ok(K, K \ c, c));
  % tridiagonal SPD (narrow band, no reordering)
  P = spdiags([-e 4*e -e], -1:1, n1, n1);
  printf('tridiag %d\n', ok(P, P \ e, e));
  % sparse right-hand side keeps a sparse result
  z = A \ sparse(b);
  printf('sparse-rhs %d %d\n', issparse(z), ok(A, full(z), b));
  % non-symmetric falls through to LU
  N = A + sparse(2, 1, 0.5, n1^3, n1^3);
  printf('nonsym %d\n', ok(N, N \ b, b));
end
