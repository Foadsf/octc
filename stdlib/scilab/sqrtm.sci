function s = sqrtm(A)
  // principal square root through the eigenvectors, or the Denman-Beavers iteration for defective matrices
  if A == [] then s = []; return; end
  [V, D] = spec(A);
  if rcond(V) > 1e-10 then
    s = V * diag(sqrt(diag(D))) * inv(V);
  else
    s = A; Z = eye(A);
    for k = 1:60, sn = (s + inv(Z)) / 2; Z = (Z + inv(s)) / 2; if norm(sn - s, 1) <= 1e-15 * norm(sn, 1) then s = sn; break; end; s = sn; end
  end
  if isreal(A) then if norm(imag(s), 1) <= 100 * %eps * norm(s, 1) then s = real(s); end; end
endfunction
