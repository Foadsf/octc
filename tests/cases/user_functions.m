1;
% functions.m - user functions, multiple returns, varargs, recursion

function [s, p] = sum_prod(a, b)
  s = a + b;
  if nargout > 1
    p = a * b;
  end
end

function r = fact(n)
  if n <= 1
    r = 1;
    return;
  end
  r = n * fact(n - 1);
end

function varargout = spread(varargin)
  for k = 1:nargin
    varargout{k} = varargin{k} * 10;
  end
end

function out = withdefault(a, b)
  if nargin < 2
    b = 100;
  end
  out = a + b;
end

function show(varargin)
  printf("show got %d args\n", numel(varargin));
  for k = 1:numel(varargin)
    disp(class(varargin{k}));
  end
end

function [mn, mx, avg] = stats(v)
  mn = min(v);
  mx = max(v);
  avg = mean(v);
end

function r = counter()
  persistent n;
  if isempty(n)
    n = 0;
  end
  n = n + 1;
  r = n;
end

[s, p] = sum_prod(3, 4)
s2 = sum_prod(10, 20)
f = fact(10)
[a, b, c] = spread(1, 2, 3);
printf("%d %d %d\n", a, b, c);
disp(withdefault(1))
disp(withdefault(1, 2))
show(1, 'x', {2}, true, int8(3))
[mn, ~, avg] = stats([4 8 15 16 23 42]);
printf("min=%d avg=%.4f\n", mn, avg);
counter(); counter();
printf("counter=%d\n", counter());
x = fact(5) + fact(3);
disp(x)
function r = fib(n)
  if n < 2
    r = n;
  else
    r = fib(n-1) + fib(n-2);
  end
end
printf("fib(20)=%d\n", fib(20));
