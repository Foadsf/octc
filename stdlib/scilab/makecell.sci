function c = makecell(dims, varargin)
  c = cell(dims(1), dims(2)); k = 1;
  for i = 1:dims(1)
    for j = 1:dims(2)
      if k <= size(varargin) then c{i, j} = varargin(k); end
      k = k + 1;
    end
  end
endfunction
