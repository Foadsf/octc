1;
% errors.m - error handling
function check_positive(x)
  if x <= 0
    error('demo:notPositive', 'value %d is not positive', x);
  end
  printf("%d ok\n", x);
end

try
  check_positive(3);
  check_positive(-2);
  disp('not reached');
catch err
  disp(err.message);
  disp(err.identifier);
end

try
  error('simple message');
catch e
  printf("caught: %s\n", e.message);
end

try
  x = [1 2 3];
  y = x(5);
catch e2
  disp('index error caught');
end

try
  undefined_function_xyz(1);
catch e3
  disp('undefined caught');
end

count = 0;
for k = 1:5
  try
    if mod(k, 2) == 0
      error('even %d', k);
    end
    count = count + 1;
  catch
    count = count + 10;
  end
end
disp(count)

unwind_protect
  disp('body');
unwind_protect_cleanup
  disp('cleanup');
end_unwind_protect

try
  try
    error('inner:id', 'inner failure');
  catch ie
    rethrow(ie);
  end
catch oe
  printf("outer got: %s (%s)\n", oe.message, oe.identifier);
end

msg = lasterr();
disp(msg)

try
  a = [1 2] + [1 2 3];
catch e4
  disp(e4.message);
end

try
  error('Octave:some-id', 'with id only');
catch e5
  disp(e5.identifier);
end

function r = safe_div(a, b)
  try
    if b == 0
      error('div by zero');
    end
    r = a / b;
  catch
    r = NaN;
  end
end
disp(safe_div(1, 0))
disp(safe_div(6, 3))
