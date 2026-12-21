function w = kernel(a, tol)
  // orthonormal basis of the null space, from the singular value decomposition
  [u, s, v] = svd(a);
  if min(size(s)) == 1 then d = s(1); else d = diag(s); end
  if argn(2) < 2 then tol = max(size(a)) * %eps * max(d); end
  w = v(:, size(find(d > tol), "*")+1:$);
endfunction
