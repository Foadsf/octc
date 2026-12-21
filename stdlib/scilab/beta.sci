function y = beta(a, b)
  y = exp(gammaln(a) + gammaln(b) - gammaln(a + b));
endfunction
