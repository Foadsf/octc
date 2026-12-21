function r = asciimat(x)
  if type(x) == 10 then
    r = [];
    for i = 1:size(x, 1), r = [r; ascii(strcat(x(i, :)))]; end
  else
    r = emptystr(size(x, 1), 1);
    for i = 1:size(x, 1), r(i) = ascii(x(i, :)); end
  end
endfunction
