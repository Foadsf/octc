function r = isascii(x)
  if type(x) == 10 then x = ascii(x); end
  r = and(x >= 0 & x < 128);
endfunction
