function h = buttmag(order, omegac, sample)
  h = ones(sample) ./ (1 + (sample / omegac) .^ (2 * order));
endfunction
