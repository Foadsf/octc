function X = cosm(A)
  if ~isreal(A) then error("cosm: octc supports real matrices"); end
  n = size(A, 1); X = expm([zeros(n, n), -A; A, zeros(n, n)]); X = X(1:n, 1:n);
endfunction
