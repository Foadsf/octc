function r = vectorfind(m, v, opt)
  // positions of the rows ("r") or columns ("c") of m equal to v
  if argn(2) < 3 then opt = "r"; end
  r = [];
  if opt == "r" then
    for i = 1:size(m, 1), if and(m(i, :) == matrix(v, 1, -1)) then r = [r, i]; end; end
  else
    for i = 1:size(m, 2), if and(m(:, i) == matrix(v, -1, 1)) then r = [r, i]; end; end
  end
endfunction
