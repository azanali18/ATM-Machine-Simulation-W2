//ATM machine simulation, one problem, two paradigms.

#include <iostream>
#include <iomanip>
#include <string>
#include <vector>
#include <memory>
#include <optional>
#include <functional>
#include <numeric>
#include <algorithm>
#include <iterator>
#include <sstream>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <ctime>
#include <utility>

using namespace std;

//  SECTION 1 - UTILITY FUNCTIONS (shared by both paradigms)
//  Input validation helpers (so bad input never crashes the program) and

static string nowTimestamp() {
    time_t t = time(nullptr);
    tm lt{};                        // broken-down local time (year, month, ...)
#ifdef _WIN32
    localtime_s(&lt, &t);
#else
    localtime_r(&t, &lt);
#endif
    char buf[32];
    strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M:%S", &lt);
    return string(buf);
}

// Input validation

// A tiny "marker" type that is THROWN when the input stream closes (Ctrl+D /
// Ctrl+Z, or piped input that ran out). Without this, the read loops below
// would retry forever. It is caught once, in main(), so the program can
// shut down cleanly - objects are destroyed normally and no exit() is needed.
struct InputClosed {};
// Called by the read functions when the input stream has ended.
[[noreturn]] static void endOfInput() {
    throw InputClosed{};
}

// Throws away whatever is left on the current input line, so a bad entry like
// "12abc" cannot leak into the next prompt.
static void clearInputBuffer() {
    cin.ignore(numeric_limits<streamsize>::max(), '\n');
}

// Reads an integer in [lo, hi]. Keeps asking until the input is valid.
// Handles non-numeric input (cin enters a "fail" state that must be cleared).
// All menus use this, so typing letters in a menu can never crash the program.
static int readInt(const string& prompt, int lo, int hi) {
    int v = 0;
    while (true) {
        cout << "  " << prompt;
      if  (cin >> v && v >= lo && v <= hi) {
            clearInputBuffer(); return v;
        }
        if (cin.eof()) endOfInput();     // stream closed -> stop asking
        cin.clear();                     // reset the fail state
        clearInputBuffer();              // discard the bad text
        cout << "  [!] Invalid. Enter a number between " << lo << " and " << hi << ".\n";
    }
}

// Reads a non-negative, finite money amount. Keeps asking until valid.
// (An amount of exactly 0 is accepted here; the banking rules reject it later.)
static double readAmount(const string& prompt) {
    double v = 0;
    while (true) {
        cout << "  " << prompt;
        if (cin >> v && v >= 0 && isfinite(v)) { clearInputBuffer(); return v; }
        if (cin.eof()) endOfInput();
        cin.clear();
        clearInputBuffer();
        cout << "  [!] Invalid amount. Try again.\n";
    }
}
// Removes leading/trailing whitespace (also strips a stray '\r' from Windows
// line endings), so " 1234 " and "1234" are treated the same.
static string trim(const string& s) {
    size_t b = s.find_first_not_of(" \t\r\n");
    if (b == string::npos) return "";                 // string was all spaces
    size_t e = s.find_last_not_of(" \t\r\n");
    return s.substr(b, e - b + 1);
}

// Reads a whole line of text (so names with spaces work) and trims it.
static string readLine(const string& prompt) {
    cout << "  " << prompt;
    string s;
    if (!getline(cin, s)) endOfInput();
    return trim(s);
}
// Output helpers 
// Prints a horizontal divider line, e.g. "  --------------------------------".
static void printLine(char c = '-', int n = 50) {
    cout << "  " << string(n, c) << "\n";
}
// Formats a number as money, e.g. 15000 -> "PKR 15000.00".
// Returns a string (instead of changing cout's flags) so output stays
// consistent everywhere in the program.
static string money(double v) {
    ostringstream os;
    os << "PKR " << fixed << setprecision(2) << v;
    return os.str();
}

//  SECTION 2 - SHARED BUSINESS RULES
//  Both paradigms use the SAME constants and validation functions, so the OOP
//  and FP ATMs are guaranteed to follow equivalent rules. These are pure
//  functions: the output depends only on the arguments, nothing is printed.
//  Every validator returns an error message, or "" when the input is valid.

namespace rules {

    //Account-type rules (Savings vs Current) 
    constexpr double SAVINGS_MIN_BALANCE = 500.0;
    constexpr double SAVINGS_WITHDRAW_LIMIT = 50000.0;
    constexpr double CURRENT_MIN_BALANCE = 0.0;
    constexpr double CURRENT_WITHDRAW_LIMIT = 200000.0;

    // Security and format rules 
    constexpr int    MAX_PIN_ATTEMPTS = 3;            // wrong PINs before locking
    constexpr size_t PIN_LENGTH = 4;
    constexpr size_t ACCOUNT_NUMBER_LENGTH = 10;

    // True when the string is non-empty and contains only the characters 0-9.
    inline bool allDigits(const string& s) {
        return !s.empty() &&
            all_of(s.begin(), s.end(),
                [](char c) { return isdigit(static_cast<unsigned char>(c)) != 0; });
    }
    // A valid PIN is exactly four digits.
    inline bool isValidPin(const string& pin) {
        return pin.size() == PIN_LENGTH && allDigits(pin);
    }
    // A holder name must be present and not unreasonably long.
    inline string validateName(const string& name) {
        if (name.empty())     return "Name cannot be empty.";
        if (name.size() > 40) return "Name is too long (max 40 characters).";
        return "";
    }
    // Checks the FORMAT of an account number (uniqueness is checked separately,
    // because it depends on which accounts already exist).
    inline string validateAccountNumberFormat(const string& number) {
        if (number.size() != ACCOUNT_NUMBER_LENGTH || !allDigits(number))
            return "Account number must be exactly 10 digits.";
        return "";
    }

    // Same check as isValidPin(), but returns a message for the registration form.
    inline string validatePin(const string& pin) {
        if (!isValidPin(pin)) return "PIN must be exactly 4 digits.";
        return "";
    }
    // The minimum balance that applies to the chosen account type.
    inline double minBalanceFor(bool savings) {
        return savings ? SAVINGS_MIN_BALANCE : CURRENT_MIN_BALANCE;
    }
    // The opening balance must satisfy the minimum balance of the chosen type.
    inline string validateInitialBalance(bool savings, double balance) {
        if (!isfinite(balance) || balance < 0) return "Balance must be a valid, non-negative number.";
        if (balance < minBalanceFor(savings))
            return string(savings ? "Savings" : "Current") +
            " accounts need an opening balance of at least " +
            money(minBalanceFor(savings)) + ".";
        return "";
    }
    // Runs every check for a new account in one go. "numberTaken" tells us whether
    // the account number already exists (each paradigm looks that up in its own
    // data structure and passes the answer in).
    inline string checkNewAccount(const string& name, const string& number,
        const string& pin, bool savings, double balance,
        bool numberTaken)
    {
        string e;
        if (!(e = validateName(name)).empty())                 return e;
        if (!(e = validateAccountNumberFormat(number)).empty()) return e;
        if (numberTaken) return "That account number is already registered.";
        if (!(e = validatePin(pin)).empty())                   return e;

        return validateInitialBalance(savings, balance);
    }
} // namespace rules

//  SECTION 3 - SHARED USER-INTERFACE HELPERS
//  Anything that must look and behave IDENTICALLY in both ATMs lives here:
//     the Logout/Exit result codes,
//     the account-summary screen used by "Show All Accounts",
//    the "Add New Account" form (same prompts, same validation).
//  Only what happens AFTER the form differs:
//    OOP -> create an object and add it to the ATM's vector
//    FP  -> build a NEW bank (vector) that contains the extra account

//  Result codes used to implement Logout and Exit
// (See "HOW LOGOUT AND EXIT WORK" in the header comment.)

// What the CUSTOMER MENU reports back to the ATM's first menu.
enum class SessionResult {
    LoggedOut,      // option 7 - go back to the first menu of the same ATM
    ExitProgram     // option 8 - the customer wants the whole program to close
};

// What an ATM's FIRST MENU reports back to main().
enum class AtmResult {
    ReturnToMainMenu,   // first-menu option 4 - show the program's main menu
    ExitProgram         // the customer chose Exit - end the whole program
};

// Prints one account as a small "card". Used by "Show All Accounts" and after
// "Add New Account" in BOTH ATMs, so both print exactly the same layout.
// It deliberately has NO parameter for the PIN: it is impossible for this
// function to reveal a customer's PIN.
static void printAccountSummary(const string& type, const string& number,
    const string& holder, double balance,
    double minBalance, double withdrawLimit,
    bool locked)
{
    printLine();
    cout << "  Type    : " << type << "\n";
    cout << "  Account : " << number << "\n";
    cout << "  Holder  : " << holder << "\n";
    cout << "  Balance : " << money(balance) << "\n";
    cout << "  Min Bal : " << money(minBalance) << "\n";
    cout << "  Limit   : " << money(withdrawLimit) << "\n";
    cout << "  Status  : " << (locked ? "LOCKED" : "ACTIVE") << "\n";
    printLine();
}


// Keeps asking until "validator" accepts the input. A blank line cancels
// (returns false). The accepted text is stored in "out".
// "validator" is any function that takes the text and returns an error message
// ("" means the text is fine).
static bool promptUntilValid(const string& prompt, string& out,
    const function<string(const string&)>& validator)
{
    while (true) {
        string s = readLine(prompt);
        if (s.empty()) return false;                 // blank = cancel
        string err = validator(s);
        if (err.empty()) { out = s; return true; }   // accepted
        cout << "  [!] " << err << "\n";             // rejected -> ask again
    }
}
// The data collected by the "Add New Account" form.
struct NewAccountForm {
    string name;
    string number;
    string pin;
    bool   savings;
    double balance;
};
// Shows the registration form. "numberExists" is supplied by the caller so the
// same form works for the OOP account list and the functional bank.
// Returns nullopt if the user cancels.
static optional<NewAccountForm> promptNewAccountForm(
    const function<bool(const string&)>& numberExists)
{
    NewAccountForm f{};
    cout << "\n  --- ADD NEW ACCOUNT (leave a text field blank to cancel) ---\n";

    // 1. Holder name.
    if (!promptUntilValid("Account holder name: ", f.name, rules::validateName))
        return nullopt;
    // 2. Account number: correct format AND not already registered.
    auto numberValidator = [&](const string& s) -> string {
        string e = rules::validateAccountNumberFormat(s);
        if (!e.empty()) return e;
        if (numberExists(s)) return "That account number is already registered.";
        return "";
        };
    if (!promptUntilValid("Account number (10 digits): ", f.number, numberValidator))
        return nullopt;

    // 3. PIN (exactly 4 digits).
    if (!promptUntilValid("Four-digit PIN: ", f.pin, rules::validatePin))
        return nullopt;

    // 4. Account type.
    f.savings = (readInt("Account type (1 = Savings, 2 = Current): ", 1, 2) == 1);
    // 5. Balance is read as text, converted, then checked against the minimum
        //    balance rule of the chosen account type.
    string balText;
    auto balanceValidator = [&](const string& s) -> string {
        try {
            size_t pos = 0;
            double v = stod(s, &pos);
            if (pos != s.size()) return "Enter a valid number.";   // e.g. "12abc"
            return rules::validateInitialBalance(f.savings, v);
        }
        catch (...) {
            return "Enter a valid number.";                        // e.g. "abc"
        }
        };
    if (!promptUntilValid("Initial balance (PKR): ", balText, balanceValidator))
        return nullopt;
    f.balance = stod(balText);
    return f;
}
// Sample accounts that BOTH implementations start with, so the two ATMs can be
// compared fairly. (savings = true -> Savings, false -> Current)
struct SeedAccount {
    const char* number;
    const char* name;
    const char* pin;
    bool        savings;
    double      balance;
};

static const SeedAccount SEED_ACCOUNTS[] = {
    { "1001234567", "Ali Hassan",      "1234", true,   75000.00 },
    { "1009876543", "Sara Malik",      "5678", false, 120000.00 },
    { "1005551234", "Usman Tariq",     "4321", true,   45500.50 },
    { "1007894561", "Ayesha Siddiqui", "9999", false, 250000.00 }
};
//  PART A - OBJECT-ORIENTED IMPLEMENTATION
//  Classes: Transaction, Account (abstract) -> SavingsAccount / CurrentAccount,
//  and ATM (owns the accounts and runs the menus).

// Transaction: one line of an account's history 
// Stores the type (DEPOSIT, WITHDRAW...), amount, balance after the operation,
// and the time. 
// (encapsulation).
class Transaction {
private:
    string type_;
    double amount_;
    double balanceAfter_;
    string timestamp_;
public:
    // The timestamp is taken from the clock automatically when the object is made.
    Transaction(string type, double amount, double bal)
        : type_(std::move(type)), amount_(amount),
        balanceAfter_(bal), timestamp_(nowTimestamp()) {
    }
    // Read-only accessors (there are no setters).
    const string& getType()         const { return type_; }
    double        getAmount()       const { return amount_; }
    double        getBalanceAfter() const { return balanceAfter_; }
    const string& getTimestamp()    const { return timestamp_; }
};

//  Account: abstract base class
// ENCAPSULATION: the balance, PIN, lock state and history are 'protected', so
//   outside code cannot change them directly - it must call deposit(),
//   withdraw(), changePIN() etc., which enforce the banking rules.
// ABSTRACTION: Account has pure virtual functions (= 0), so it is an abstract
//   class: you cannot create a plain Account, only a SavingsAccount or
//   CurrentAccount.
class Account {
protected:
    string              accountNumber_;
    string              holderName_;
    string              pin_;              // never printed anywhere
    double              balance_;
    bool                locked_;
    int                 failedAttempts_;
    vector<Transaction> history_;

    // The rule shared by withdraw() and transferOut(): the amount must be
    // positive, within this account type's per-transaction limit, and must not
    // push the balance below this account type's minimum balance.
    // Written once here so the two operations can never drift apart.
    // (It calls the virtual functions, so Savings and Current each get their
    // own limit/minimum automatically - polymorphism.)
    bool canDebit(double amt) const {
        if (amt <= 0 || amt > getWithdrawalLimit()) return false;   // limit rule
        return balance_ - amt >= getMinBalance();                   // minimum-balance rule
    }
public:
    static constexpr int MAX_PIN_ATTEMPTS = rules::MAX_PIN_ATTEMPTS;

    Account(string num, string name, string pin, double bal)
        : accountNumber_(std::move(num)), holderName_(std::move(name)),
        pin_(std::move(pin)), balance_(bal),
        locked_(false), failedAttempts_(0) {
    }
    // Virtual destructor: required because Account objects are deleted through
        // base-class pointers (unique_ptr<Account>). Without it, the derived
        // part of the object would not be destroyed correctly.
    virtual ~Account() = default;

    //  Pure virtual functions: INHERITANCE + POLYMORPHISM
    // Each derived class supplies its own answer. Base-class code such as
    // withdraw() calls these and automatically gets the right rule for the
    // actual account type at runtime.
    virtual string getType()            const = 0;
    virtual double getMinBalance()      const = 0;
    virtual double getWithdrawalLimit() const = 0;
    //  Read-only accessors (no setters: state changes only via methods)
    const string& getAccountNumber() const { return accountNumber_; }
    const string& getHolderName()    const { return holderName_; }
    double        getBalance()       const { return balance_; }
    bool          isLocked()         const { return locked_; }
    int           remainingAttempts() const {
        return max(0, MAX_PIN_ATTEMPTS - failedAttempts_);
    }
    //  Authentication 
    // Correct PIN resets the failure counter. After MAX_PIN_ATTEMPTS wrong
    // tries the account locks and refuses all further logins.
    bool verifyPIN(const string& in) {
        if (locked_) return false;
        if (in == pin_) { failedAttempts_ = 0; return true; }
        if (++failedAttempts_ >= MAX_PIN_ATTEMPTS) locked_ = true;
        return false;
    }
    // Changing the PIN needs the old PIN and a valid new (4-digit) PIN.
    bool changePIN(const string& oldPin, const string& newPin) {
        if (oldPin != pin_) return false;
        if (!rules::isValidPin(newPin)) return false;
        pin_ = newPin;
        history_.emplace_back("PIN-CHG", 0.0, balance_);
        return true;
    }

    // Banking operations (each MUTATES this object's state) 
    bool deposit(double amt) {
        if (amt <= 0) return false;                       // reject invalid amount
        balance_ += amt;
        history_.emplace_back("DEPOSIT", amt, balance_);
        return true;
    }

    // Uses canDebit(), which uses the polymorphic getWithdrawalLimit() and
    // getMinBalance(), so the same code enforces different rules for Savings
    // and Current accounts.
    bool withdraw(double amt) {
        if (!canDebit(amt)) return false;
        balance_ -= amt;
        history_.emplace_back("WITHDRAW", amt, balance_);
        return true;
    }
    // Sending side of a transfer. It follows the same limit and minimum-balance
    // rules as withdraw() (via canDebit) so both paradigms treat transfers
    // equivalently.
    bool transferOut(double amt, const string& toAcc) {
        if (!canDebit(amt)) return false;
        balance_ -= amt;
        history_.emplace_back("TRF-OUT->" + toAcc, amt, balance_);
        return true;
    }
    // Receiving side of a transfer (always succeeds: money is only added).
    void transferIn(double amt, const string& fromAcc) {
        balance_ += amt;
        history_.emplace_back("TRF-IN<-" + fromAcc, amt, balance_);
    }
    // Adds up every DEPOSIT in the history. Written with an ordinary loop and a
    // changing variable ("total") - the imperative style. The functional
    // version of this (functional::totalDeposits) uses std::accumulate instead.
    double totalDeposits() const {
        double total = 0.0;
        for (const auto& t : history_)
            if (t.getType() == "DEPOSIT") total += t.getAmount();
        return total;
    }
    // Polymorphic summary: works for any account type 
    // getType()/getMinBalance()/getWithdrawalLimit() are virtual, so the same
    // call prints the right values for Savings and for Current. The PIN is
    // not passed on (see printAccountSummary).
    void printSummary() const {
        printAccountSummary(getType(), accountNumber_, holderName_, balance_,
            getMinBalance(), getWithdrawalLimit(), locked_);
    }
    // Prints the last N transactions (default 10), then the totals.
    void printStatement(int lastN = 10) const {
        cout << "\n  --- MINI STATEMENT (" << getType() << ") ---\n";
        int start = max(0, static_cast<int>(history_.size()) - lastN);
        if (history_.empty()) cout << "  No transactions.\n";
        for (int i = start; i < static_cast<int>(history_.size()); ++i) {
            const auto& t = history_[i];
            cout << "  " << left << setw(22) << t.getType()
                << setw(12) << fixed << setprecision(2) << t.getAmount()
                << setw(14) << t.getBalanceAfter()
                << "  " << t.getTimestamp() << "\n";
        }
        cout << "  Total deposits: " << money(totalDeposits()) << "\n";
        cout << "  Current Balance: " << money(balance_) << "\n";
    }
};

// SavingsAccount: INHERITS from Account 
// Inherits all data and behaviour; only supplies the savings-specific rules:
// a PKR 500 minimum balance and a PKR 50,000 per-withdrawal limit.
// 'override' makes the compiler check we really are overriding a base method.
class SavingsAccount : public Account {
public:
    SavingsAccount(string num, string name, string pin, double bal)
        : Account(std::move(num), std::move(name), std::move(pin), bal) {
    }

    string getType()            const override { return "SAVINGS"; }
    double getMinBalance()      const override { return rules::SAVINGS_MIN_BALANCE; }
    double getWithdrawalLimit() const override { return rules::SAVINGS_WITHDRAW_LIMIT; }
};
//  CurrentAccount: INHERITS from Account 
// Business-style account: no minimum balance and a higher withdrawal limit
// (PKR 200,000). Same interface as SavingsAccount, different behaviour.
class CurrentAccount : public Account {
public:
    CurrentAccount(string num, string name, string pin, double bal)
        : Account(std::move(num), std::move(name), std::move(pin), bal) {
    }

    string getType()            const override { return "CURRENT"; }
    double getMinBalance()      const override { return rules::CURRENT_MIN_BALANCE; }
    double getWithdrawalLimit() const override { return rules::CURRENT_WITHDRAW_LIMIT; }
};
//  ATM: manages accounts and the customer session 
// Owns every account through unique_ptr<Account> (a vector of BASE-class
// pointers holding DERIVED objects = polymorphism). The ATM talks to accounts
// only through the Account interface, so it never needs to know whether an
// account is Savings or Current.
//
// Menu flow:   run()  -->  login()  -->  session()
//   run()     : the first menu (Insert Card / Show All / Add Account / Exit)
//   login()   : asks for account number + PIN, handles the 3-strike lock
//   session() : the customer menu (8 options); returns a SessionResult
class ATM {
private:
    vector<unique_ptr<Account>> accounts_;
    Account* current_ = nullptr;   // logged-in account (not owned); nullptr = nobody
    //  One small private method per customer-menu operation 
        // Each one is only ever called from session(), i.e. while current_ points
        // to a successfully logged-in account.

        // Customer option 1: show the balance.
    void showBalance() const {
        cout << "  Balance: " << money(current_->getBalance()) << "\n";
    }

    // Customer option 2: deposit. The account object validates the amount.
    void depositMoney() {
        double a = readAmount("Enter deposit amount: ");
        if (current_->deposit(a))
            cout << "  Deposit successful!\n  New balance: "
            << money(current_->getBalance()) << "\n";
        else cout << "  [!] Deposit rejected (amount must be greater than zero).\n";
    }

    // Customer option 3: withdraw. The account object enforces its own limit
    // and minimum balance.
    void withdrawMoney() {
        double a = readAmount("Enter withdrawal amount: ");
        if (current_->withdraw(a))
            cout << "  Withdrawal successful!\n  New balance: "
            << money(current_->getBalance()) << "\n";
        else cout << "  [!] Rejected (amount limit or minimum-balance rule).\n";
    }

    // Customer option 4: transfer to another account. The destination is
    // checked BEFORE asking for the amount, so the user is not asked for an
    // amount that cannot be used.
    void transferMoney() {
        string to = readLine("Destination account: ");
        if (to == current_->getAccountNumber()) {
            cout << "  [!] Cannot transfer to same account.\n";
            return;
        }
        if (!findAccount(to)) { cout << "  [!] Account not found.\n"; return; }
        double a = readAmount("Amount: ");
        if (transfer(current_->getAccountNumber(), to, a))
            cout << "  Transfer successful!\n  Your new balance: "
            << money(current_->getBalance()) << "\n";
        else cout << "  [!] Transfer rejected (amount limit or minimum-balance rule).\n";
    }

    // Customer option 5: print the mini statement.
    void showStatement() const {
        current_->printStatement();
    }

    // Customer option 6: change PIN (needs the old PIN and a new 4-digit PIN).
    void changePin() {
        string o = readLine("Old PIN: ");
        string n = readLine("New 4-digit PIN: ");
        cout << (current_->changePIN(o, n)
            ? "  PIN changed successfully.\n"
            : "  [!] Failed (wrong old PIN, or new PIN is not 4 digits).\n");
    }

    // The customer menu 
    // Runs until the customer chooses Logout (7) or Exit (8).
    //   7 Logout -> forget the logged-in account, return LoggedOut
    //               (run() then shows the first menu again).
    //   8 Exit   -> forget the logged-in account, return ExitProgram
    //               (run() passes it up to main(), which ends the program).
    // The menu is only reachable after login() succeeded, so a customer can
    // never perform banking operations without logging in.
    SessionResult session() {
        while (true) {
            cout << "\n  Welcome, " << current_->getHolderName()
                << " [" << current_->getType() << "]\n";
            cout << "  1. Balance Inquiry\n"
                "  2. Deposit\n"
                "  3. Withdraw\n"
                "  4. Transfer\n"
                "  5. Mini Statement\n"
                "  6. Change PIN\n"
                "  7. Logout\n"
                "  8. Exit\n";
            int c = readInt("Select: ", 1, 8);

            switch (c) {
            case 1: showBalance();   break;
            case 2: depositMoney();  break;
            case 3: withdrawMoney(); break;
            case 4: transferMoney(); break;
            case 5: showStatement(); break;
            case 6: changePin();     break;
            case 7:
                current_ = nullptr;                       // log out
                cout << "  Logged out. Thank you!\n";
                return SessionResult::LoggedOut;
            default:                                      // 8
                current_ = nullptr;                       // log out first, then...
                cout << "  Exiting the ATM. Goodbye!\n";
                return SessionResult::ExitProgram;        // ...ask for a full exit
            }
        }
    }
    // Interactive "Add New Account" flow: collect details with the shared form,
    // then register the account. The new account is stored in accounts_, so it
    // can be used for login straight away.
    void addAccountInteractive() {
        auto form = promptNewAccountForm(
            [this](const string& n) { return findAccount(n) != nullptr; });
        if (!form) { cout << "  Registration cancelled.\n"; return; }

        string err = registerAccount(form->name, form->number, form->pin,
            form->savings, form->balance);
        if (!err.empty()) { cout << "  [!] " << err << "\n"; return; }

        cout << "\n  Account created successfully!\n";
        findAccount(form->number)->printSummary();
    }
    // Login (first-menu option 1). Returns the account when the card number and
    // PIN are correct, or nullptr when login fails (unknown/locked account, or
    // the account just got locked by too many wrong PINs).
    Account* login() {
        string accNo = readLine("Account number: ");
        Account* acc = findAccount(accNo);
        if (!acc) { cout << "  [!] Account not found.\n"; return nullptr; }
        if (acc->isLocked()) { cout << "  [!] Account is LOCKED.\n"; return nullptr; }

        // Keep asking for the PIN until it is right or the account locks.
        while (!acc->isLocked()) {
            string pin = readLine("PIN: ");
            if (acc->verifyPIN(pin)) {
                cout << "  Login successful.\n";
                return acc;
            }
            if (!acc->isLocked())
                cout << "  [!] Wrong PIN. " << acc->remainingAttempts()
                << " attempt(s) remaining.\n";
        }
        cout << "  [!] Account LOCKED after too many failures.\n";
        return nullptr;
    }

public:
    // Looks an account up by number; nullptr when there is no match.
    Account* findAccount(const string& accNo) {
        for (auto& a : accounts_)
            if (a->getAccountNumber() == accNo) return a.get();
        return nullptr;
    }

    size_t accountCount() const { return accounts_.size(); }
    // Takes OWNERSHIP of an account (unique_ptr is moved into the vector).
    void addAccount(unique_ptr<Account> a) { accounts_.push_back(std::move(a)); }

    // Validates and registers a new account. Returns "" on success, or the
    // reason it was rejected. Chooses the right DERIVED class (polymorphism:
    // both are stored as unique_ptr<Account>).
    string registerAccount(const string& name, const string& number,
        const string& pin, bool savings, double balance)
    {
        string err = rules::checkNewAccount(name, number, pin, savings, balance,
            findAccount(number) != nullptr);
        if (!err.empty()) return err;

        if (savings) addAccount(make_unique<SavingsAccount>(number, name, pin, balance));
        else         addAccount(make_unique<CurrentAccount>(number, name, pin, balance));
        return "";
    }
    // Moves money between two accounts: debit the sender, then credit the
    // receiver. If the sender's rules reject it, nothing changes.
    bool transfer(const string& fromNo, const string& toNo, double amt) {
        Account* src = findAccount(fromNo);
        Account* dst = findAccount(toNo);
        if (!src || !dst || src == dst) return false;
        if (!src->transferOut(amt, toNo)) return false;
        dst->transferIn(amt, fromNo);
        return true;
    }
    // First menu option 2: polymorphic listing - printSummary() behaves
    // correctly for every account type, and never shows a PIN.
    void printAllAccounts() const {
        cout << "\n  --- Accounts registered with this ATM (polymorphic listing) ---\n";
        for (const auto& a : accounts_) a->printSummary();
    }

    // Main ATM loop (the card-insertion menu).
    //   1 Insert Card  -> login(); on success open the customer session
    //   2 Show All     -> list accounts (no PINs)
    //   3 Add Account  -> registration form
    //   4 Exit         -> return ReturnToMainMenu (main shows the main menu)
    // If the customer picks Exit (8) inside the session, session() reports
    // ExitProgram and we immediately pass that request on to main().
    AtmResult run() {
        while (true) {
            cout << "\n  ATM Machine through OOP implementation\n"
                "  1. Insert Card (Login)\n"
                "  2. Show All Accounts\n"
                "  3. Add New Account\n"
                "  4. Exit\n";
            int c = readInt("Select: ", 1, 4);

            switch (c) {
            case 1: {
                Account* acc = login();
                if (acc) {
                    current_ = acc;
                    if (session() == SessionResult::ExitProgram)
                        return AtmResult::ExitProgram;        // propagate to main()
                    // LoggedOut: simply loop and show this first menu again.
                }
                break;
            }
            case 2: printAllAccounts();      break;
            case 3: addAccountInteractive(); break;
            default: return AtmResult::ReturnToMainMenu;      // 4
            }
        }
    }
};

// Builds an ATM pre-loaded with the shared sample accounts and runs it.
// Returns whatever the ATM reports, so main() knows whether to show the main
// menu again or close the program.
static AtmResult runOOPATM() {
    ATM atm;
    for (const auto& s : SEED_ACCOUNTS) {
        if (s.savings) atm.addAccount(make_unique<SavingsAccount>(s.number, s.name, s.pin, s.balance));
        else           atm.addAccount(make_unique<CurrentAccount>(s.number, s.name, s.pin, s.balance));
    }
    return atm.run();
}
//  PART B - FUNCTIONAL IMPLEMENTATION
//  Same ATM problem, functional style:

namespace functional {

    // One history line. A plain data record with no behavior.
    struct Transaction {
        string type;
        double amount;
        double balanceAfter;
        string timestamp;
    };

    //  Account: a plain data structure (no methods, no hidden state) 
    // Compare with the OOP class: there, data and behaviour live together; here
    // the data is a simple struct and the behaviour lives in separate functions.
    // The rules (minBalance / withdrawLimit) are stored as DATA instead of being
    // supplied by virtual functions in subclasses.
    struct Account {
        string number;
        string holder;
        string pin;               // never printed anywhere
        double balance;
        int    failedAttempts;
        bool   locked;
        string type;              // "SAVINGS" or "CURRENT"
        double minBalance;        // rule stored as data
        double withdrawLimit;     // rule stored as data
        vector<Transaction> history;
    };
    // The whole bank is just a list of account snapshots. Operations take a Bank
    // and return a NEW Bank. (A production FP system would use persistent data
    // structures to avoid copying; copying is fine at this scale and keeps the
    // idea clear.)
    using Bank = vector<Account>;

    // Constructor-equivalent pure function: builds a brand-new account value.
    Account makeAccount(string num, string name, string pin, double bal,
        string type, double minBal, double maxWith)
    {
        return Account{ std::move(num), std::move(name), std::move(pin),
                        bal, 0, false, std::move(type),
                        minBal, maxWith,{} };
    }

    // Chooses the Savings or Current rules (from the shared "rules" namespace).
    // This is the functional counterpart of picking SavingsAccount/CurrentAccount.
    Account makeAccountOfType(string num, string name, string pin, double bal, bool savings) {
        if (savings)
            return makeAccount(std::move(num), std::move(name), std::move(pin), bal,
                "SAVINGS", rules::SAVINGS_MIN_BALANCE, rules::SAVINGS_WITHDRAW_LIMIT);
        return makeAccount(std::move(num), std::move(name), std::move(pin), bal,
            "CURRENT", rules::CURRENT_MIN_BALANCE, rules::CURRENT_WITHDRAW_LIMIT);
    }
    //  Core pure functions: debit and credit 
    // The timestamp is passed IN as a parameter. Reading the clock inside these
    // functions would make them impure.
    optional<Account> debit(Account a, double amt, string label, const string& ts) {
        if (amt <= 0 || amt > a.withdrawLimit) return nullopt;    // limit rule
        if (a.balance - amt < a.minBalance)    return nullopt;    // minimum-balance rule
        a.balance -= amt;
        a.history.push_back({ std::move(label), amt, a.balance, ts });
        return a;                                                 // the NEW state
    }
    // Adds money. The caller must already have checked that amt > 0.
    Account credit(Account a, double amt, string label, const string& ts) {
        a.balance += amt;
        a.history.push_back({ std::move(label), amt, a.balance, ts });
        return a;
    }

    //  Pure function: deposit
    // Returns a NEW account with the extra money, or nullopt for an invalid amount.
    // The input account is never modified.
    optional<Account> deposit(Account a, double amt, const string& ts) {
        if (amt <= 0) return nullopt;
        return credit(std::move(a), amt, "DEPOSIT", ts);
    }

    //  Pure function: withdraw 
    // Validates (limit + minimum balance) and returns the new state, or nullopt.
    optional<Account> withdraw(Account a, double amt, const string& ts) {
        return debit(std::move(a), amt, "WITHDRAW", ts);
    }

    //  Pure function: authenticate
    // Returns BOTH the updated account (failure counter / lock state changed) and
    // whether the PIN was accepted. Nothing is mutated: a new snapshot is returned.
    struct AuthResult {
        Account account;
        bool    success;
    };

    AuthResult authenticate(Account a, const string& pin) {
        if (a.locked) return { a, false };                         // locked: always refuse
        if (pin == a.pin) { a.failedAttempts = 0; return { a, true }; }
        ++a.failedAttempts;                                        // wrong PIN: count it
        if (a.failedAttempts >= rules::MAX_PIN_ATTEMPTS) a.locked = true;
        return { a, false };
    }

    //  Pure function: change PIN 
    // Needs the old PIN and a valid new PIN; otherwise returns nullopt.
    optional<Account> changePin(Account a, const string& oldPin,
        const string& newPin, const string& ts)
    {
        if (oldPin != a.pin || !rules::isValidPin(newPin)) return nullopt;
        a.pin = newPin;
        a.history.push_back({ "PIN-CHG", 0.0, a.balance, ts });
        return a;
    }

    //  Higher-order function: apply any operation to an account 
    // "op" is a function passed in as an argument. Works for any operation that
    // takes an account, whether it returns Account or optional<Account>.
    template <typename A, typename Op>
    auto applyOperation(A a, Op op) -> decltype(op(std::move(a))) {
        return op(std::move(a));
    }


    //  Higher-order helper: chain optional results ("and then") 
    // If the previous step failed (empty optional), the failure is passed along
    // and the next function is skipped; otherwise the next function runs on the
    // value. This is how we compose steps that can fail, without if-chains.
    template <typename T, typename F>
    auto andThen(const optional<T>& v, F f) -> decltype(f(*v)) {
        if (!v) return nullopt;
        return f(*v);
    }

    //  FUNCTIONAL COMPOSITION: transfer = debit source, THEN credit target
    // A pair holds the (source, destination) accounts. If the debit is rejected,
    // the whole transfer is rejected and nothing changes (no partial transfer).
    using AccountPair = pair<Account, Account>;

    optional<AccountPair> transfer(const Account& src, const Account& dst,
        double amt, const string& ts)
    {
        return andThen(
            debit(src, amt, "TRF-OUT->" + dst.number, ts),            // step 1
            [&](const Account& newSrc) -> optional<AccountPair> {     // step 2
                return AccountPair{ newSrc,
                                    credit(dst, amt, "TRF-IN<-" + src.number, ts) };
            });
    }

    // Higher-order function that RETURNS a function: "a transfer of this amount".
    // The returned function can be stored, passed around, or reused.
    function<optional<AccountPair>(const AccountPair&)>
        composeTransfer(double amt, string ts) {
        return [amt, ts](const AccountPair& state) {
            return transfer(state.first, state.second, amt, ts);
            };
    }

    //  Bank-level pure functions (state = vector of accounts) 

    // Looks up an account by number. Returns a copy, or nullopt if not found.
    optional<Account> findAccount(const Bank& bank, const string& number) {
        auto it = find_if(bank.begin(), bank.end(),
            [&](const Account& a) { return a.number == number; });
        if (it == bank.end()) return nullopt;
        return *it;
    }

    // Returns a NEW bank in which the account with the same number is replaced by
    // "updated". (The bank is taken by value, so the caller's bank is untouched.)
    Bank withAccount(Bank bank, const Account& updated) {
        for (auto& a : bank)
            if (a.number == updated.number) { a = updated; break; }
        return bank;
    }

    // Pure validation for registration: "" when OK, else the reason. Uses the same
    // shared rules as the OOP version.
    string validateNewAccount(const Bank& bank, const string& name, const string& number,
        const string& pin, bool savings, double balance)
    {
        return rules::checkNewAccount(name, number, pin, savings, balance,
            findAccount(bank, number).has_value());
    }

    // Returns a NEW bank containing the extra account. (Invalid details give back
    // an unchanged copy of the bank - callers should validate first.)
    Bank registerAccount(Bank bank, const string& name, const string& number,
        const string& pin, bool savings, double balance)
    {
        if (!validateNewAccount(bank, name, number, pin, savings, balance).empty())
            return bank;
        bank.push_back(makeAccountOfType(number, name, pin, balance, savings));
        return bank;
    }

    // Transfers between two accounts in the bank. Returns the NEW bank, or
    // nullopt when the transfer is not allowed (unknown/same account, rule broken).
    optional<Bank> transferBetween(const Bank& bank, const string& from, const string& to,
        double amt, const string& ts)
    {
        if (from == to) return nullopt;
        auto src = findAccount(bank, from);
        auto dst = findAccount(bank, to);
        if (!src || !dst) return nullopt;

        auto result = composeTransfer(amt, ts)(AccountPair{ *src, *dst });
        return andThen(result, [&](const AccountPair& p) -> optional<Bank> {
            return withAccount(withAccount(bank, p.first), p.second);
            });
    }

    // --- Reduce with std::accumulate: total deposits in the history ---
    // Folds the whole history into one number without any loop or mutable variable.
    double totalDeposits(const Account& a) {
        return accumulate(a.history.begin(), a.history.end(), 0.0,
            [](double sum, const Transaction& t) {
                return sum + (t.type == "DEPOSIT" ? t.amount : 0.0);
            });
    }

    // --- Map with std::transform: turn the last N transactions into text lines ---
    // Same column layout as the OOP mini statement.
    vector<string> recentStatement(const Account& a, size_t n = 10) {
        size_t start = (a.history.size() > n) ? a.history.size() - n : 0;
        vector<string> out;
        transform(a.history.begin() + static_cast<ptrdiff_t>(start), a.history.end(),
            back_inserter(out),
            [](const Transaction& t) {
                ostringstream os;
                os << left << setw(22) << t.type
                    << setw(12) << fixed << setprecision(2) << t.amount
                    << setw(14) << t.balanceAfter
                    << "  " << t.timestamp;
                return os.str();
            });
        return out;
    }

    // Builds the starting bank from the shared sample accounts.
    Bank seedBank() {
        Bank bank;
        for (const auto& s : SEED_ACCOUNTS)
            bank.push_back(makeAccountOfType(s.number, s.name, s.pin, s.balance, s.savings));
        return bank;
    }

    //  Menu flow:  runInteractive() --> uiLogin() --> runCustomerSession()
    //    runInteractive()     : the first menu (Insert Card / Show All / Add / Exit)
    //    uiLogin()            : asks for account number + PIN, handles the lock
    //    runCustomerSession() : the customer menu (8 options); returns a
    //                           SessionOutcome (the new state + Logout/Exit)


    // The state of the ATM: the whole bank, plus who is logged in ("" = nobody).
    struct AtmState {
        Bank   bank;
        string user;
    };

    // What the customer menu hands back: the NEXT state (so changes such as new
    // balances are not lost) together with how the session ended (Logout or
    // Exit). It is a plain value - the functional way to "return two things".
    struct SessionOutcome {
        AtmState      state;
        SessionResult result;
    };

    // Returns the logged-in account, or nullopt (after telling the user to log in).
    // Every banking handler calls this first, so no operation can run unless
    // somebody has successfully logged in.
    static optional<Account> requireLogin(const AtmState& s) {
        if (s.user.empty()) {
            cout << "  [!] Please login first (option 1).\n";
            return nullopt;
        }
        return findAccount(s.bank, s.user);
    }

    // ---- First-menu handlers ----------------------------------------------------

    // First menu, option 1: Login. PIN checking is done by the pure authenticate()
    // function; this handler just feeds it input and stores the NEW account
    // snapshot it returns (so wrong attempts and the lock are remembered).
    // On success the returned state has "user" set; on failure "user" stays empty.
    static AtmState uiLogin(AtmState s) {
        // Safety guard: the first menu is only shown while nobody is logged in.
        if (!s.user.empty()) {
            cout << "  [!] Already logged in. Logout first (option 7).\n";
            return s;
        }
        string number = readLine("Account number: ");
        auto found = findAccount(s.bank, number);
        if (!found) { cout << "  [!] Account not found.\n"; return s; }
        if (found->locked) { cout << "  [!] Account is LOCKED.\n"; return s; }

        // Keep asking for the PIN until it is right or the account locks.
        Account acc = *found;
        while (!acc.locked) {
            string pin = readLine("PIN: ");
            AuthResult r = authenticate(acc, pin);           // pure call
            acc = r.account;
            s.bank = withAccount(s.bank, acc);               // keep attempt count / lock
            if (r.success) {
                s.user = acc.number;                         // NEW state: logged in
                cout << "  Login successful.\n";
                return s;
            }
            if (!acc.locked)
                cout << "  [!] Wrong PIN. "
                << (rules::MAX_PIN_ATTEMPTS - acc.failedAttempts)
                << " attempt(s) remaining.\n";
        }
        cout << "  [!] Account LOCKED after too many failures.\n";
        return s;
    }

    // First menu, option 2: Show All Accounts. Read-only. Uses the same shared
    // printAccountSummary() as the OOP ATM, which has no PIN parameter, so a PIN
    // can never be displayed.
    static void uiShowAccounts(const AtmState& s) {
        cout << "\n  --- Accounts registered with this ATM (functional listing) ---\n";
        for (const auto& a : s.bank)
            printAccountSummary(a.type, a.number, a.holder, a.balance,
                a.minBalance, a.withdrawLimit, a.locked);
    }

    // First menu, option 3: Add New Account. Same form as OOP; then a pure
    // function returns a NEW bank, which immediately contains the new account
    // (so it can be used for login right away).
    static AtmState uiAddAccount(AtmState s) {
        auto form = promptNewAccountForm(
            [&](const string& n) { return findAccount(s.bank, n).has_value(); });
        if (!form) { cout << "  Registration cancelled.\n"; return s; }

        string err = validateNewAccount(s.bank, form->name, form->number, form->pin,
            form->savings, form->balance);
        if (!err.empty()) { cout << "  [!] " << err << "\n"; return s; }

        s.bank = registerAccount(s.bank, form->name, form->number, form->pin,
            form->savings, form->balance);
        cout << "\n  Account created successfully!\n";
        // Show the new account with the same card layout the OOP ATM uses.
        const Account created = *findAccount(s.bank, form->number);
        printAccountSummary(created.type, created.number, created.holder, created.balance,
            created.minBalance, created.withdrawLimit, created.locked);
        return s;
    }
    //  Customer-menu handlers 
   // Customer option 1: balance inquiry (read-only: no new state).
    static void uiBalance(const AtmState& s) {
        if (auto acc = requireLogin(s))
            cout << "  Balance: " << money(acc->balance) << "\n";
    }

    // Customer option 2: deposit. Pure deposit() returns the new account; we
    // store it in a new state and print.
    static AtmState uiDeposit(AtmState s) {
        auto acc = requireLogin(s);
        if (!acc) return s;

        double amt = readAmount("Enter deposit amount: ");
        string ts = nowTimestamp();
        // applyOperation = higher-order function; the lambda is the operation.
        auto updated = applyOperation(*acc, [&](Account a) { return deposit(std::move(a), amt, ts); });
        if (!updated) {
            cout << "  [!] Deposit rejected (amount must be greater than zero).\n";
            return s;
        }
        s.bank = withAccount(s.bank, *updated);
        cout << "  Deposit successful!\n  New balance: " << money(updated->balance) << "\n";
        return s;
    }

    // Customer option 3: withdraw. Pure withdraw() validates and returns the new
    // account or nullopt.
    static AtmState uiWithdraw(AtmState s) {
        auto acc = requireLogin(s);
        if (!acc) return s;

        double amt = readAmount("Enter withdrawal amount: ");
        auto updated = withdraw(*acc, amt, nowTimestamp());
        if (!updated) {
            cout << "  [!] Rejected (amount limit or minimum-balance rule).\n";
            return s;
        }
        s.bank = withAccount(s.bank, *updated);
        cout << "  Withdrawal successful!\n  New balance: " << money(updated->balance) << "\n";
        return s;
    }

    // Customer option 4: transfer. transferBetween() composes debit + credit and
    // returns a new bank. The destination is checked BEFORE asking for the
    // amount (same order as the OOP ATM).
    static AtmState uiTransfer(AtmState s) {
        auto acc = requireLogin(s);
        if (!acc) return s;

        string to = readLine("Destination account: ");
        if (to == acc->number) { cout << "  [!] Cannot transfer to same account.\n"; return s; }
        if (!findAccount(s.bank, to)) { cout << "  [!] Account not found.\n"; return s; }

        double amt = readAmount("Amount: ");
        auto newBank = transferBetween(s.bank, acc->number, to, amt, nowTimestamp());
        if (!newBank) {
            cout << "  [!] Transfer rejected (amount limit or minimum-balance rule).\n";
            return s;
        }
        s.bank = *newBank;
        cout << "  Transfer successful!\n  Your new balance: "
            << money(findAccount(s.bank, acc->number)->balance) << "\n";
        return s;
    }

    // Customer option 5: mini statement. transform() builds the lines,
    // accumulate() the total deposits. Read-only.
    static void uiStatement(const AtmState& s) {
        auto acc = requireLogin(s);
        if (!acc) return;

        cout << "\n  --- MINI STATEMENT (" << acc->type << ") ---\n";
        if (acc->history.empty()) cout << "  No transactions.\n";
        for (const auto& line : recentStatement(*acc, 10))
            cout << "  " << line << "\n";
        cout << "  Total deposits: " << money(totalDeposits(*acc)) << "\n";
        cout << "  Current Balance: " << money(acc->balance) << "\n";
    }

    // Customer option 6: change PIN. Pure changePin() returns the new account or
    // nullopt.
    static AtmState uiChangePin(AtmState s) {
        auto acc = requireLogin(s);
        if (!acc) return s;

        string oldPin = readLine("Old PIN: ");
        string newPin = readLine("New 4-digit PIN: ");
        auto updated = changePin(*acc, oldPin, newPin, nowTimestamp());
        if (!updated) {
            cout << "  [!] Failed (wrong old PIN, or new PIN is not 4 digits).\n";
            return s;
        }
        s.bank = withAccount(s.bank, *updated);
        cout << "  PIN changed successfully.\n";
        return s;
    }
    //  The customer menu 
    // It is only entered after uiLogin() succeeded; requireLogin() inside every
    // handler is a second line of defence.
    static SessionOutcome runCustomerSession(AtmState s) {
        while (true) {
            auto acc = requireLogin(s);
            if (!acc)                                  // nobody logged in: nothing to show
                return { s, SessionResult::LoggedOut };

            cout << "\n  Welcome, " << acc->holder << " [" << acc->type << "]\n";
            cout << "  1. Balance Inquiry\n"
                "  2. Deposit\n"
                "  3. Withdraw\n"
                "  4. Transfer\n"
                "  5. Mini Statement\n"
                "  6. Change PIN\n"
                "  7. Logout\n"
                "  8. Exit\n";
            int c = readInt("Select: ", 1, 8);

            switch (c) {
            case 1: uiBalance(s);               break;
            case 2: s = uiDeposit(s);           break;
            case 3: s = uiWithdraw(s);          break;
            case 4: s = uiTransfer(s);          break;
            case 5: uiStatement(s);             break;
            case 6: s = uiChangePin(s);         break;
            case 7:
                s.user.clear();                                  // new state: logged out
                cout << "  Logged out. Thank you!\n";
                return { s, SessionResult::LoggedOut };
            default:                                             // 8
                s.user.clear();                                  // log out first, then...
                cout << "  Exiting the ATM. Goodbye!\n";
                return { s, SessionResult::ExitProgram };        // ...ask for a full exit
            }
        }
    }

    // ---- The interactive functional ATM (first menu) ----------------------------
    //   1 Insert Card  -> uiLogin(); on success open the customer session
    //   2 Show All     -> list accounts (no PINs)
    //   3 Add Account  -> registration form
    //   4 Exit         -> return ReturnToMainMenu (main shows the main menu)
    // If the customer picks Exit (8) inside the session, it reports ExitProgram
    // and we immediately pass that request on to main().
    AtmResult runInteractive() {
        AtmState state{ seedBank(), "" };      // initial immutable-style state

        while (true) {
            cout << "\n  ATM Machine through Functional implementation\n"
                "  1. Insert Card (Login)\n"
                "  2. Show All Accounts\n"
                "  3. Add New Account\n"
                "  4. Exit\n";

            int c = readInt("Select: ", 1, 4);
            switch (c) {
            case 1: {
                state = uiLogin(state);
                if (!state.user.empty()) {                       // login succeeded
                    SessionOutcome outcome = runCustomerSession(state);
                    state = outcome.state;                       // keep any changes
                    if (outcome.result == SessionResult::ExitProgram)
                        return AtmResult::ExitProgram;           // propagate to main()
                    // LoggedOut: simply loop and show this first menu again.
                }
                break;
            }
            case 2: uiShowAccounts(state);    break;
            case 3: state = uiAddAccount(state); break;
            default: return AtmResult::ReturnToMainMenu;         // 4
            }
        }
    }
    // namespace functional


// "accepted (detail)" / "rejected (detail)" - a uniform result string.
    static string outcome(bool ok, const string& detail) {
        return string(ok ? "accepted" : "rejected") + "  (" + detail + ")";
    }

    static void runComparison() {
        cout << "\n  " << string(60, '=') << "\n";
        cout << "  SAME PROBLEM, TWO PARADIGMS - IDENTICAL INPUTS\n";
        cout << "  " << string(60, '=') << "\n";
        cout << "  A = Savings account (opening PKR 10000.00)\n";
        cout << "  B = Current account (opening PKR 25000.00)\n";

        const string A = "2000000001";
        const string B = "2000000002";
        const string ts = nowTimestamp();     // one timestamp supplied to the pure functions

        // ---- OOP side: objects held by an ATM, changed in place ----
        ATM atm;
        atm.addAccount(make_unique<SavingsAccount>(A, "Demo Saver", "1111", 10000.0));
        atm.addAccount(make_unique<CurrentAccount>(B, "Demo Current", "2222", 25000.0));
        Account& oopA = *atm.findAccount(A);       // references to the live objects
        Account& oopB = *atm.findAccount(B);

        // ---- FP side: a bank value, replaced by a new bank after every change ----
        functional::Bank bank;
        bank.push_back(functional::makeAccountOfType(A, "Demo Saver", "1111", 10000.0, true));
        bank.push_back(functional::makeAccountOfType(B, "Demo Current", "2222", 25000.0, false));
        const functional::Bank initialBank = bank;     // snapshot of the starting state

        // Small helper lambdas so each test step below stays short.
        auto fpA = [&]() { return *functional::findAccount(bank, A); };   // current FP account A
        auto fpB = [&]() { return *functional::findAccount(bank, B); };   // current FP account B
        // Stores a successful result in the bank; returns whether it succeeded.
        auto commit = [&](const optional<functional::Account>& r) {
            if (r) bank = functional::withAccount(bank, *r);
            return r.has_value();
            };
        // Text showing both balances on each side, for the printed report.
        auto oopBals = [&]() { return "A = " + money(oopA.getBalance()) + ", B = " + money(oopB.getBalance()); };
        auto fpBals = [&]() { return "A = " + money(fpA().balance) + ", B = " + money(fpB().balance); };

        // One row of the report: a title plus the OOP result and the FP result.
        struct Step { string title, oop, fp; };
        vector<Step> steps;
        auto record = [&](const string& title, bool o, bool f) {
            steps.push_back({ title, outcome(o, oopBals()), outcome(f, fpBals()) });
            };

        // 1. Deposit
        {
            bool o = oopA.deposit(5000);
            bool f = commit(functional::deposit(fpA(), 5000, ts));
            record("Deposit 5000 into A", o, f);
        }
        // 2. Valid withdrawal
        {
            bool o = oopA.withdraw(3000);
            bool f = commit(functional::withdraw(fpA(), 3000, ts));
            record("Withdraw 3000 from A", o, f);
        }
        // 3. Far too large
        {
            bool o = oopA.withdraw(999999);
            bool f = commit(functional::withdraw(fpA(), 999999, ts));
            record("Withdraw 999999 from A (over limit)", o, f);
        }
        // 4. Would break Savings minimum balance (12000 - 11600 = 400 < 500)
        {
            bool o = oopA.withdraw(11600);
            bool f = commit(functional::withdraw(fpA(), 11600, ts));
            record("Withdraw 11600 from A (min-balance rule)", o, f);
        }
        // 5. Valid transfer
        {
            bool o = atm.transfer(A, B, 2000);
            auto t = functional::transferBetween(bank, A, B, 2000, ts);
            if (t) bank = *t;
            record("Transfer 2000 from A to B", o, t.has_value());
        }
        // 6. Transfer over the Savings limit
        {
            bool o = atm.transfer(A, B, 50000);
            auto t = functional::transferBetween(bank, A, B, 50000, ts);
            if (t) bank = *t;
            record("Transfer 50000 from A to B (rejected)", o, t.has_value());
        }
        // 7-9. PIN changes
        {
            bool o = oopA.changePIN("1111", "4321");
            bool f = commit(functional::changePin(fpA(), "1111", "4321", ts));
            record("Change A's PIN 1111 -> 4321", o, f);
        }
        {
            bool o = oopA.changePIN("0000", "5555");
            bool f = commit(functional::changePin(fpA(), "0000", "5555", ts));
            record("Change PIN with WRONG old PIN", o, f);
        }
        {
            bool o = oopA.changePIN("4321", "12ab");
            bool f = commit(functional::changePin(fpA(), "4321", "12ab", ts));
            record("Change PIN to non-numeric '12ab'", o, f);
        }
        // 10-11. Lockout after 3 wrong PINs, then the correct PIN is refused
        {
            for (int i = 0; i < 3; ++i) oopB.verifyPIN("0000");
            for (int i = 0; i < 3; ++i)
                bank = functional::withAccount(bank, functional::authenticate(fpB(), "0000").account);
            steps.push_back({ "3 wrong PINs on B",
                              string("locked = ") + (oopB.isLocked() ? "yes" : "no"),
                              string("locked = ") + (fpB().locked ? "yes" : "no") });
        }
        {
            bool o = oopB.verifyPIN("2222");
            auto r = functional::authenticate(fpB(), "2222");
            bank = functional::withAccount(bank, r.account);
            steps.push_back({ "Correct PIN on locked B",
                              outcome(o, oopB.isLocked() ? "still locked" : "unlocked"),
                              outcome(r.success, r.account.locked ? "still locked" : "unlocked") });
        }
        // 12-14. Account registration (same validation rules on both sides)
        {
            string oe = atm.registerAccount("New User", A, "1234", true, 5000);
            string fe = functional::validateNewAccount(bank, "New User", A, "1234", true, 5000);
            if (fe.empty()) bank = functional::registerAccount(bank, "New User", A, "1234", true, 5000);
            steps.push_back({ "Register DUPLICATE account number",
                              outcome(oe.empty(), oe.empty() ? "registered" : oe),
                              outcome(fe.empty(), fe.empty() ? "registered" : fe) });
        }
        {
            string oe = atm.registerAccount("New User", "2000000003", "1234", true, 100);
            string fe = functional::validateNewAccount(bank, "New User", "2000000003", "1234", true, 100);
            if (fe.empty()) bank = functional::registerAccount(bank, "New User", "2000000003", "1234", true, 100);
            steps.push_back({ "Register Savings with balance 100",
                              outcome(oe.empty(), oe.empty() ? "registered" : oe),
                              outcome(fe.empty(), fe.empty() ? "registered" : fe) });
        }
        {
            string oe = atm.registerAccount("New User", "2000000003", "1234", false, 0);
            string fe = functional::validateNewAccount(bank, "New User", "2000000003", "1234", false, 0);
            if (fe.empty()) bank = functional::registerAccount(bank, "New User", "2000000003", "1234", false, 0);
            steps.push_back({ "Register Current with balance 0",
                              outcome(oe.empty(), "accounts = " + to_string(atm.accountCount())),
                              outcome(fe.empty(), "accounts = " + to_string(bank.size())) });
        }
        //  Print the side-by-side results 
        int same = 0, n = 0;
        for (const auto& st : steps) {
            ++n;
            bool eq = (st.oop == st.fp);
            if (eq) ++same;
            cout << "\n  [" << n << "] " << st.title << "\n";
            cout << "      OOP : " << st.oop << "\n";
            cout << "      FP  : " << st.fp << "\n";
            cout << "      " << (eq ? "=> SAME result" : "=> DIFFERENT result  <-- investigate") << "\n";
        }
        cout << "\n  Equivalent results in " << same << " of " << n << " steps.\n";

        // ---- What really differs: how state is handled ----
        cout << "\n  " << string(60, '-') << "\n";
        cout << "  HOW STATE IS HANDLED\n";
        cout << "  " << string(60, '-') << "\n";
        double initialA = functional::findAccount(initialBank, A)->balance;
        cout << "  OOP: account A is ONE object, mutated in place.\n"
            "       Balance now " << money(oopA.getBalance())
            << " - the original value is gone.\n";
        cout << "  FP : the starting snapshot is still " << money(initialA)
            << " (never modified);\n"
            "       the current state is a different value, " << money(fpA().balance) << ".\n";

        cout << "\n  FP-only tools on A's history:\n";
        cout << "    accumulate -> total deposits = " << money(functional::totalDeposits(fpA())) << "\n";
        cout << "    transform  -> recent transactions:\n";
        for (const auto& line : functional::recentStatement(fpA(), 5))
            cout << "      " << line << "\n";

        cout << "\n  Summary:\n"
            "    OOP -> data + behaviour together; objects mutated by methods;\n"
            "           polymorphism picks Savings/Current rules at runtime.\n"
            "    FP  -> data and functions separate; immutable snapshots transformed\n"
            "           by pure functions; rules stored as data; failure = optional.\n";
}


// ============================================================================
//  MAIN MENU
//  Option 1 -> interactive OOP ATM
//  Option 2 -> interactive Functional ATM
//  Option 3 -> scripted side-by-side comparison using identical inputs
//  Option 4 -> exit
//
//  main() is the ONE place that decides when the program ends. Each ATM
//  returns an AtmResult:
//     ReturnToMainMenu -> the user picked "Exit" on the ATM's first menu, so
//                         we simply loop and show this main menu again.
//     ExitProgram      -> the customer picked "Exit" (option 8) in the customer
//                         menu, so we leave main() and the whole program ends.
//  If the input stream closes, the read helpers throw InputClosed, which is
//  caught here so the program also ends cleanly in that case.
// ============================================================================

// Printed whenever the program is about to close normally.
static void printGoodbye() {
    cout << "\n  Thank you for using the ATM Machine. Goodbye!\n";
}

int main() {
#ifdef _WIN32
    system("title ATM - W2 Worked Example");   // sets the console window title
#endif

    try {
        while (true) {
            cout << "\n  ATM Machine W2 Project\n";
            cout << "  One problem solved using two paradigms\n";
            cout << "  Main Menu\n";
            cout << "  1. Run OOP Implementation\n";
            cout << "  2. Run Functional Implementation\n";
            cout << "  3. Compare OOP and FP\n";
            cout << "  4. Exit\n";
            cout << string(60, '-') << "\n";

            int c = readInt("Select: ", 1, 4);
            switch (c) {
            case 1:
                if (runOOPATM() == AtmResult::ExitProgram) {
                    printGoodbye();
                    return 0;                  // customer chose Exit: close everything
                }
                break;                         // otherwise: back to the main menu
            case 2:
                if (functional::runInteractive() == AtmResult::ExitProgram) {
                    printGoodbye();
                    return 0;                  // customer chose Exit: close everything
                }
                break;                         // otherwise: back to the main menu
            case 2:
                if (functional::runInteractive() == AtmResult::ExitProgram) {
                    printGoodbye();
                    return 0;                  // customer chose Exit: close everything
                }
                break;
            case 3:
                runComparison();
                break;
            default:                           // 4
                printGoodbye();
                return 0;
            }
        }
    }
    catch (const InputClosed&) {
        // Input ended (Ctrl+D / Ctrl+Z or piped input ran out): stop cleanly.
        cout << "\n  [!] Input stream closed. Exiting program.\n";
        return 0;
    }
}