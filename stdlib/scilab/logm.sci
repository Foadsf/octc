function l = logm(A)
  [V, D] = spec(A);
  if rcond(V) < 1e-12 then error("logm: the matrix is not diagonalizable"); end
  l = V * diag(log(diag(D))) * inv(V);
  if isreal(A) then if norm(imag(l), 1) <= 100 * %eps * norm(l, 1) then l = real(l); end; end
endfunction
