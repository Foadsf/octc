classdef Account
  % value class: copies are independent
  properties
    owner = 'nobody';
    balance = 0;
    history = [];
  end
  properties (Constant)
    FEE = 2.5;
    BANK = 'octc';
  end
  properties (Dependent)
    net
  end
  properties (Access = private)
    secret_ = 42;
  end
  methods
    function obj = Account(owner, balance)
      if nargin > 0
        obj.owner = owner;
      end
      if nargin > 1
        obj.balance = balance;
      end
    end
    function obj = deposit(obj, amount)
      obj.balance = obj.balance + amount;
      obj.history(end+1) = amount;
    end
    function obj = withdraw(obj, amount)
      if amount > obj.balance
        error('Account:insufficient', 'insufficient funds: %g > %g', amount, obj.balance);
      end
      obj.balance -= amount + Account.FEE;
      obj.history(end+1) = -amount;
    end
    function v = get.net(obj)
      v = obj.balance - numel(obj.history);
    end
    function s = describe(obj)
      s = sprintf('%s has %.2f', obj.owner, obj.balance);
    end
    function r = secret(obj)
      r = obj.secret_;
    end
    function r = plus(a, b)
      r = Account(a.owner, a.balance + b.balance);
    end
    function r = eq(a, b)
      r = strcmp(a.owner, b.owner) && a.balance == b.balance;
    end
    function disp(obj)
      printf('<Account %s: %g>\n', obj.owner, obj.balance);
    end
  end
  methods (Static)
    function obj = fromStruct(s)
      obj = Account(s.owner, s.balance);
    end
    function n = count()
      n = 7;
    end
  end
end
