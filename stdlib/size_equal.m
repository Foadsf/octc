function tf = size_equal (varargin)
  % true when all arguments have the same dimensions
  tf = true;
  if (nargin < 2)
    return;
  end
  s = size (varargin{1});
  for k = 2:nargin
    if (! isequal (size (varargin{k}), s))
      tf = false;
      return;
    end
  end
end
