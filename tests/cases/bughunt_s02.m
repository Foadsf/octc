1;
% bughunt_s02 - break inside switch in a loop breaks only the switch (S2)
for i = 1:3
  switch i
    case 1
      disp(1)
      break
    case 2
      disp(2)
      break
    otherwise
      disp(3)
  end
end
disp("done")
switch 1
  case 1
    disp("a")
    break
    disp("unreachable")
  otherwise
    disp("b")
end
disp("after")
