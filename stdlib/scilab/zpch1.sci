function [poles, gain] = zpch1(n, epsilon, omegac)
  g = ((1 + sqrt(1 + epsilon ^ 2)) / epsilon) ^ (1 / n); a = (g - 1 / g) / 2; b = (g + 1 / g) / 2;
  t = %pi * (1:2:2 * n - 1) / (2 * n);
  poles = omegac * (-a * sin(t) + %i * b * cos(t));
  gain = abs(real(prod(poles)));
  if modulo(n, 2) == 0 then gain = gain / sqrt(1 + epsilon ^ 2); end
endfunction
