function c = num2cell(m)
  c = cell(size(m, 1), size(m, 2));
  for i = 1:size(m, "*"), c{i} = m(i); end
endfunction
