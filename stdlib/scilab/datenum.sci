function n = datenum(y, m, d, h, mn, s)
  if argn(2) == 0 then c = clock(); y = c(1); m = c(2); d = c(3); h = c(4); mn = c(5); s = c(6);
  elseif argn(2) == 1 then c = [y, zeros(1, 6 - size(y, 2))]; y = c(1); m = c(2); d = c(3); h = c(4); mn = c(5); s = c(6);
  elseif argn(2) == 3 then h = 0; mn = 0; s = 0; end
  y = y + floor((m - 1) / 12); m = pmodulo(m - 1, 12) + 1;
  k = [306 337 0 31 61 92 122 153 184 214 245 275];
  z = y - bool2s(m < 3);
  n = d + matrix(k(m), size(m)) + 365 * z + floor(z / 4) - floor(z / 100) + floor(z / 400) + 60 + (h + (mn + s / 60) / 60) / 24;
endfunction
