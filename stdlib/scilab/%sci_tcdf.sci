function p = %sci_tcdf(t, n)
  p = 1 - %sci_pbeta(n / (n + t ^ 2), n / 2, 0.5) / 2;
endfunction
