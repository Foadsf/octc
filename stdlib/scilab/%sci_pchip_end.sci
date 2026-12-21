function d = %sci_pchip_end(h1, h2, s1, s2)
  d = ((2 * h1 + h2) * s1 - h1 * s2) / (h1 + h2);
  if d * s1 <= 0 then d = 0; elseif s1 * s2 <= 0 & abs(d) > 3 * abs(s1) then d = 3 * s1; end
endfunction
