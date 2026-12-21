function X = sinm(A)
  if ~isreal(A) then error("sinm: octc supports real matrices"); end
  n = size(A, 1); X = expm([zeros(n, n), -A; A, zeros(n, n)]); X = X(n+1:$, 1:n);
endfunction
