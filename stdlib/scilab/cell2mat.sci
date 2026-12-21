function m = cell2mat(c)
  m = [];
  for i = 1:size(c, 1)
    r = [];
    for j = 1:size(c, 2), r = [r, c{i, j}]; end
    m = [m; r];
  end
endfunction
