function y = bitset(x, pos, v)
  if argn(2) < 3 then v = 1; end
  p = double(pos) - 1; has = modulo(floor(double(x) ./ 2 .^ p), 2);
  y = iconvert(double(x) + (v - has) .* 2 .^ p, inttype(x));
endfunction
