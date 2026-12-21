function [n, s] = weekday(d)
  n = pmodulo(floor(d) - 1, 7); n(n == 0) = 7;
  nm = ["Sat" "Sun" "Mon" "Tue" "Wed" "Thu" "Fri"];
  n = pmodulo(floor(d) - 2, 7) + 1; nm = ["Sun" "Mon" "Tue" "Wed" "Thu" "Fri" "Sat"];
  s = matrix(nm(n), size(d));
endfunction
