function [pols, gain] = zpbutt(n, omegac)
  a = (%pi / 2) / n * (n + 1:2:3 * n);
  pols = omegac * exp(%i * a);
  gain = abs(real((-omegac) ^ n));
endfunction
