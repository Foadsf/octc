function h = cheb1mag(n, omegac, epsilon, sample)
  t = sample / omegac; c = zeros(t);
  k = find(abs(t) <= 1); if k <> [] then c(k) = cos(n * acos(t(k))); end
  k = find(abs(t) > 1); if k <> [] then c(k) = cosh(n * acosh(abs(t(k)))); end
  h = ones(t) ./ (1 + (epsilon * c) .^ 2);
endfunction
