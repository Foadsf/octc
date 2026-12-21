function varargout = %sci_alongdim(f, x, o)
  // [a, b] = f(vector) for the whole matrix, every column ("r", 1) or every row ("c", 2)
  if x == [] then varargout = list(%nan, %nan); return; end
  if o == "r" | o == 1 then
    a = zeros(1, size(x, 2)); b = a;
    for j = 1:size(x, 2), [a(j), b(j)] = f(x(:, j)); end
  elseif o == "c" | o == 2 then
    a = zeros(size(x, 1), 1); b = a;
    for i = 1:size(x, 1), [a(i), b(i)] = f(x(i, :)'); end
  else
    [a, b] = f(x(:));
  end
  varargout = list(a, b);
endfunction
