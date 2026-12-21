function y = ifftshift(x)
  y = x; [m, n] = size(x);
  if m > 1 then y = y([floor(m/2)+1:m, 1:floor(m/2)], :); end
  if n > 1 then y = y(:, [floor(n/2)+1:n, 1:floor(n/2)]); end
endfunction
