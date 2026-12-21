function R = rref(A, tol)
  R = A; [m, n] = size(A);
  if argn(2) < 2 then tol = 2 * %eps * norm(A, "inf") * max(m, n); end
  k = 1; l = 1;
  while k <= m & l <= n
    [mx, p] = max(abs(R(k:m, l)));
    p = p(1) + k - 1;
    if mx <= tol then
      R(k:m, l) = 0; l = l + 1;
    else
      R([k, p], l:n) = R([p, k], l:n);
      R(k, l:n) = R(k, l:n) / R(k, l);
      i = [1:k-1, k+1:m];
      if i <> [] then R(i, l:n) = R(i, l:n) - R(i, l) * R(k, l:n); end
      k = k + 1; l = l + 1;
    end
  end
endfunction
