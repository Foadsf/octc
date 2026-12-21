function y = fftshift(x, job)
  if argn(2) < 2 then job = "all"; end
  y = x; [m, n] = size(x);
  if (job == "all" | job == 1 | job == "r") & m > 1 then y = y([ceil(m/2)+1:m, 1:ceil(m/2)], :); end
  if (job == "all" | job == 2 | job == "c") & n > 1 then y = y(:, [ceil(n/2)+1:n, 1:ceil(n/2)]); end
endfunction
