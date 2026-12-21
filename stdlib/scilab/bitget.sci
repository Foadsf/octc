function y = bitget(x, pos)
  y = iconvert(modulo(floor(double(x) ./ 2 .^ (double(pos) - 1)), 2), inttype(x));
endfunction
