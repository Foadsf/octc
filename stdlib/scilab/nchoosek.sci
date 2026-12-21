function c = nchoosek(n, k)
  k = min(k, n - k);
  c = 1;
  for i = 1:k, c = c * (n - k + i) / i; end
  c = round(c);
endfunction
