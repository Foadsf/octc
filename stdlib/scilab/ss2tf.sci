function h = ss2tf(sl)
  // transfer function by the Leverrier-Faddeev recursion
  [A, B, C, D] = abcd(sl);
  dt = sl.dt; v = "s";
  if dt == [] then dt = "c"; end
  if dt <> "c" then v = "z"; end
  n = size(A, 1);
  if n == 0 then h = D; return; end
  M = eye(n, n); c = 1; N = list(C * B);
  for k = 1:n
    AM = A * M; c = [-trace(AM) / k, c];
    M = AM + c(1) * eye(n, n);
    if k < n then N($ + 1) = C * M * B; end
  end
  den = poly(c, v, "coeff"); [p, m] = size(D);
  num = D * den;
  for i = 1:p
    for j = 1:m
      cc = zeros(1, n);
      for k = 1:n, Nk = N(k); cc(n - k + 1) = Nk(i, j); end
      num(i, j) = D(i, j) * den + poly(cc, v, "coeff");
    end
  end
  h = syslin(dt, num ./ (den * ones(p, m)));
endfunction
