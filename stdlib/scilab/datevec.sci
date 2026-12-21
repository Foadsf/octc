function varargout = datevec(n)
  n = n(:); d = floor(n); s = round((n - d) * 86400 * 1e6) / 1e6; k = s >= 86400; d = d + bool2s(k); s(k) = 0;
  z = d - 61 + 0; e = floor(z / 146097); doe = z - e * 146097;
  yoe = floor((doe - floor(doe / 1460) + floor(doe / 36524) - floor(doe / 146096)) / 365);
  y = yoe + e * 400; doy = doe - (365 * yoe + floor(yoe / 4) - floor(yoe / 100)); mp = floor((5 * doy + 2) / 153);
  dd = doy - floor((153 * mp + 2) / 5) + 1; m = mp + 3; j = bool2s(m > 12); m = m - 12 * j; y = y + j;
  h = floor(s / 3600); mi = floor((s - h * 3600) / 60); s = s - h * 3600 - mi * 60;
  if argn(1) < 2 then varargout = list([y m dd h mi s]); else varargout = list(y, m, dd, h, mi, s); end
endfunction
