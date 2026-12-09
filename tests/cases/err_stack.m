function err_stack
  % caught errors carry the call stack Octave reports: names, lines, columns
  try
    outer_fn (3);
  catch err
    disp (err.message);
    for k = 1:numel (err.stack)
      printf ('%s %d %d\n', err.stack(k).name, err.stack(k).line, err.stack(k).column);
    end
    disp (size (err.stack));
  end
  try
    q = 1;
    w = q + undefined_thing_xyz;
  catch err
    disp (err.message);
  end
  try
    f = @(v) v(5);
    f ([1 2]);
  catch err
    disp (err.message);
    printf ('%s\n', err.stack(1).name);
  end
  try
    error ('my:id', 'value %d too large', 7);
  catch err
    printf ('%s | %s\n', err.identifier, err.message);
  end
  try
    error ('literal %d text');
  catch err
    disp (err.message);
  end
end

function outer_fn (n)
  inner_fn (n + 1);
end

function inner_fn (m)
  if m > 2
    error ('inner failed with %d', m);
  end
end
