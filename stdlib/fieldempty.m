function tf = fieldempty (s, name)
  % (Forge struct) logical array of the size of S: true where field NAME is empty
  if (nargin != 2)
    print_usage ();
  end
  tf = false (size (s));
  for e = 1:numel (s)
    tf(e) = isempty (s(e).(name));
  end
end
