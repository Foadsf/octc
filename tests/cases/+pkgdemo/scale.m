function y = scale(x, k)
  if nargin < 2
    k = 2;
  end
  y = helper(x) * k;
end

function r = helper(x)
  r = x + 0;
end
