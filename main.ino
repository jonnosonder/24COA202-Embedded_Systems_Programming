// F420675

#include <Wire.h>
#include <Adafruit_RGBLCDShield.h>
#include <utility/Adafruit_MCP23017.h>
#include <EEPROM.h>

/*The code bellow is not mine, this is from the MemoryFree library where I have copied out the only code I need, rather than importing the whole library*/
#ifdef __arm__
// should use uinstd.h to define sbrk but Due causes a conflict
extern "C" char *sbrk(int incr);
#else   // __ARM__
extern char *__brkval;
#endif  // __arm__

int freeMemory() {
  char top;
#ifdef __arm__
  return &top - reinterpret_cast<char *>(sbrk(0));
#elif defined(CORE_TEENSY) || (ARDUINO > 103 && ARDUINO != 151)
  return &top - __brkval;
#else   // __arm__
  return __brkval ? &top - __brkval : &top - __malloc_heap_start;
#endif  // __arm__
}
/*End of MemoryFree library code snippet*/

/*
  Command on cmd to run to test program
  python tester.py COM4
*/

/*
  Command List to Copy and Test:
  ADD-0000002-6-Software_Engineer
  ADD-0000001-3-some_name
  PST-0000001-PEN
  GRD-0000001-7
  SAL-0000001-45000.1231
  CJT-0000001-BATMAN
  DEL-0000001

  ADD-6359870-6-Software_Engineer
  ADD-3356872-4-Guard
  ADD-1425466-8-HR_Manager
  SAL-6359870-45000
  PST-6359870-PEN (ERROR)
  PST-1425466-PEN (ERROR)
  GRD-1425466-50 (ERROR)
  PST-6359870-PEN (ERROR)
  PST-6359870-1 (ERROR)
  GRD-3499234-6 (ERROR)
  SAL-1425466-71250
  PST-1425466-NPEN
  CJT-3356872-Security-Guard (ERROR)
  SAL-3356872-31300
  ADD-23577172-5-Care_Taker (ERROR)
  ADD-2357712-Care_Taker (ERROR)
  ADD-2357712-5-Care@Taker (ERROR)
  ADD-2357712-5-CT (ERROR)
  ADD-2357712-5- (ERROR)
  ADD-2357712-5-Care_taker
  ADD-3356872-7-Swim_Instructor (ERROR)
  ADD9872334-7- Swim_Instructor (ERROR)
  DEL-3356872
*/

//create arduino dispaly screen variable
Adafruit_RGBLCDShield lcd = Adafruit_RGBLCDShield();

// define custom character
byte customUpArrowChar[] = { 0b00100, 0b01010, 0b10001, 0b00100, 0b00100, 0b00100, 0b00100, 0b00000 };
byte customDownArrowChar[] = { 0b00000, 0b00100, 0b00100, 0b00100, 0b00100, 0b10001, 0b01010, 0b00100 };

// variables used to record the time between events
unsigned long startTimeDelay = millis();
unsigned long currentMills;
#define oneSecond 1000
#define twoSecond 2000

unsigned long selectPressedStart;

// constants for the machine states
enum machineStates {
  synchronisation = 0,
  main,
  studentID
} state = synchronisation;

// constants for the 'main' substates
enum machineMainSubstates {
  notOnPensionsAccounts = 0,
  allAccounts,
  annualPensions,
  monthlySalary,
  monthlyTax,
  monthlyPensionCont
} mainSubstate = allAccounts;

// define the structure for each account, with each piece of information with their data type
struct account {
  uint8_t grade;
  bool pension;
  double salary;
  long id;
  char title[18];
};

// variables to store account details
#define accountsArrayLength 30                 // maximum accounts that can be stored
struct account accounts[accountsArrayLength];  // array of account (structs)
uint8_t accountTail = 0;                       // free spot in the array
account *liveAccounts[accountsArrayLength];    // array of pointers, this contain the only accounts needed for the current menu
#define nullValue 10000000
#define sizeOfAccount sizeof(account);
#define sizeOfInt sizeof(int);

// variables for the scrolling text
bool titleNeedToScroll = false;
uint8_t scrollingTitleIndex = 0;
#define scrollTick 400
#define scrollTickDelay 1200  // 3*scrollTick

// calculate the next index of the text when scrolling
#define scrollIndexCalculator(index, len) ((index) + (1)) % ((len) + (6));

// store protocols stings as constants and pension state strings
#define ADD "ADD"
#define PST "PST"
#define GRD "GRD"
#define SAL "SAL"
#define CJT "CJT"
#define DEL "DEL"
#define ROM "ROM"
#define PEN "PEN"
#define NPEN "NPEN"

// this is for the EEPROM
const char EEPROM_IDENTITY[] = "33oWr3f9=_iSw9ta-ipR";
String ROMcode;          // stores the code to toggle the EEPROM
bool ROMactive = false;  // to use or not use the EEPROM
#define ROMactive_ADDRESS 21
#define ROMcode_ADDRESS ROMactive_ADDRESS + 1
#define accountTail_ADDRESS ROMcode_ADDRESS + 11
#define accountStruct_ADDRESS accountTail_ADDRESS + 1

// HCI set values
#define pensionContribution 0.061
#define personalAllowance 12570
#define basicValue 50270
#define basicRate 0.2
#define basicRateValue (50270 - 12570) * 0.2
#define higherValue 125140
#define higherRate 0.4
#define higherRateValue (125140 - 50270) * 0.4
#define additionalRate 0.45

// This boolean indicates if an error has occured, so the program does not print "DONE!"
bool errorOccured;

// when a new events occur the correct boolean will change indicating a certain update is needed
bool needToUpdateLiveAccounts = true;  // menu change, account is modified or added
bool needToUpdateScreen = true;        // menu chnage, account is modified or added, up or down button pressed to change which account is being viewed, coming back from the select state
bool needToPrintSelectScreen = true;   // when the state is changed to Select for the first time to write info on the screen

// store the previous state of a button, so we know when the button has been released
bool buttonStatesHistory[] = { false, false, false, false, false };

// Run setup and one time only commands
void setup() {
  // beging the arduino
  Serial.begin(9600);
  lcd.begin(16, 2);

  lcd.setBacklight(3);  // set backlight to yellow

  // create the custom character and assign id to that character
  lcd.createChar(0, customUpArrowChar);
  lcd.createChar(1, customDownArrowChar);

  //clearEEPROM();  // set all EEPROM to zero a.k.a clear EEPROM, this is used for Debuging

  // set all account id value to the "nullValue" value, this makes it so we can sort the accounts
  for (uint8_t x = 0; x < accountsArrayLength; x++) {
    accounts[x].id = nullValue;
    //Serial.println(accounts[x].id);
  }

  validateEEPROM();

  // start time to wait for, done at the end as this is when the arduino main code in the loop will begin
  startTimeDelay = millis();
}

void loop() {
  uint8_t buttonStates = lcd.readButtons();  // read live current button states

  // FSM use switch case statement to select which state the machine is in
  switch (state) {
    case synchronisation:
      static String recvString;

      /* send an R every two seconds by calculating the last time it sent an R via
        storing the last time in 'startTime' and calculating the difference to the
        current time, if its greater than 2000 milliseconds then send an R and set 'startTime'
        to the current time now */
      currentMills = millis();
      if (currentMills - startTimeDelay > twoSecond) { // if it has been more than two second
        startTimeDelay = currentMills;
        Serial.print(F("R")); // output 'R' to the serial
      }

      // checks if any message has been sent to the arduino and changes state if it perfectly matches 'BEGIN' or the EEPROM code (no 'NL' or 'CR')
      if (Serial.available() > 0) {
        recvString = Serial.readString();
        if (((ROMactive) && (recvString == ROMcode)) || ((!ROMactive) && (recvString == F("BEGIN")))) {
          state = main;
          lcd.setBacklight(7);
          Serial.println(F("UDCHARS,FREERAM,EEPROM,SCROLL,HCI"));
        }
      }
      break;
    case main:
      // initialise variables for the live current accounts to show on screen
      static uint8_t liveAccountsLength;    // how many accounts are there for the current menu
      static uint8_t liveAccountIndex = 0;  // which account the user is looking at

      // if new information has been added or modified
      if (needToUpdateLiveAccounts) {
        //Serial.println(F("DEBUG: Updating live accounts pointers"));
        uint8_t tempNumberOfAccounts = 0;
        switch (mainSubstate) {  // select which substate main is in
          case notOnPensionsAccounts:
            // get the address of all acounts that are not on pension
            for (uint8_t x = 0; x < accountTail; x++) {
              if ((accounts[x].id != nullValue) and (accounts[x].pension != true)) {
                liveAccounts[tempNumberOfAccounts] = &(accounts[x]);
                tempNumberOfAccounts += 1;
              }
            }
            break;
          case allAccounts:
            // get the address of all accounts
            for (uint8_t x = 0; x < accountTail; x++) {
              if (accounts[x].id != nullValue) {
                liveAccounts[tempNumberOfAccounts] = &(accounts[x]);
                tempNumberOfAccounts += 1;
              }
            }
            break;
          case annualPensions:
            // get the address of all accounts that are on pension
            for (uint8_t x = 0; x < accountTail; x++) {
              if ((accounts[x].id != nullValue) and (accounts[x].pension == true)) {
                liveAccounts[tempNumberOfAccounts] = &(accounts[x]);
                tempNumberOfAccounts += 1;
              }
            }
            break;
          case monthlySalary:
            // get the address of all accounts, the monthly calculation will be done when displaying each accounts balance
            for (uint8_t x = 0; x < accountTail; x++) {
              if (accounts[x].id != nullValue) {
                liveAccounts[tempNumberOfAccounts] = &(accounts[x]);
                tempNumberOfAccounts += 1;
              }
            }
            break;
          case monthlyTax:
            // get the address of all accounts, all monthly tax calculations will be done when displaying each accounts balance
            for (uint8_t x = 0; x < accountTail; x++) {
              if (accounts[x].id != nullValue) {
                liveAccounts[tempNumberOfAccounts] = &(accounts[x]);
                tempNumberOfAccounts += 1;
              }
            }
            break;
          case monthlyPensionCont:
            // get the address of all accounts that are on pension, then the monthly calculation will be done when displaying each accounts balance
            for (uint8_t x = 0; x < accountTail; x++) {
              if ((accounts[x].id != nullValue) and (accounts[x].pension == true)) {
                liveAccounts[tempNumberOfAccounts] = &(accounts[x]);
                tempNumberOfAccounts += 1;
              }
            }
            break;
        }
        liveAccountsLength = tempNumberOfAccounts;
        needToUpdateLiveAccounts = false;
        //Serial.println(F("DEBUG: Done updating live accounts pointers"));
      }

      if (needToUpdateScreen) {  // if a change has happened involving the screen then update the screen
        //Serial.println(F("DEBUG: Updating screen text"));
        lcd.clear();  // clear the whole screen to write in new information

        // check that there is accounts to display
        if (liveAccountsLength != 0) {
          // check if up and down arrows are need and write them on the screen if need
          if (liveAccountsLength > 1) {
            //Serial.println(F("DEBUG: Drawing Arrows"));
            if (liveAccountIndex != 0) {
              lcd.setCursor(0, 0);
              lcd.write(0);
            }
            if (liveAccountIndex != liveAccountsLength - 1) {
              lcd.setCursor(0, 1);
              lcd.write(1);
            }
            //Serial.println(F("DEBUG: Done drawing Arrows"));
          }

          // write the account's grade to the screen
          lcd.setCursor(1, 0);
          lcd.print(String((*liveAccounts[liveAccountIndex]).grade));

          // write the account's pension to the screen
          lcd.setCursor(3, 0);
          if ((*liveAccounts[liveAccountIndex]).pension) {
            lcd.print(F(" PEN"));  // there is a space before the text for the padding of the text
            lcd.setBacklight(2);
          } else {
            lcd.print(F("NPEN"));
            lcd.setBacklight(1);
          }

          /* Calculate what the balance should be depending on the substate*/
          static String formattingNumber;  // used to make sure there is leading zeros before the numbers
          // now these if statments are used to do any calculations remaining for the HCI menu it's on
          if (mainSubstate == monthlySalary) {
            double monthlyValue = (*liveAccounts[liveAccountIndex]).salary / 12;
            formattingNumber = String(monthlyValue);  // divide by 12 to find monthly salary
          } else if ((mainSubstate == monthlyTax) && ((*liveAccounts[liveAccountIndex]).salary != 0)) {
            /*Calculate the monthly tax that the account has to pay,
              1st check if the account is on a pension and take out the pension contribution if it is
              2nd check which tax bracket it is in and perform calculation to find how much tax to pay
              3rd divide by 12 to find monthly tax*/
            double startingBalance = (*liveAccounts[liveAccountIndex]).salary;
            double calculatingBalance = 0;
            if ((*liveAccounts[liveAccountIndex]).pension) {
              startingBalance *= 1 - pensionContribution;
            }
            //Serial.println("DEBUG: annually - " + String(calculatingBalance));
            if ((startingBalance > personalAllowance) && (startingBalance <= basicValue)) {
              calculatingBalance += (startingBalance - personalAllowance) * basicRate;
            } else if ((startingBalance > basicValue) && (startingBalance <= higherValue)) {
              calculatingBalance += basicRateValue;
              calculatingBalance += (startingBalance - basicValue) * higherRate;
            } else if (startingBalance > higherValue){
              calculatingBalance += basicRateValue + higherRateValue;
              calculatingBalance += (startingBalance - higherValue) * additionalRate;
            }
            //Serial.println("DEBUG: annually - " + String(calculatingBalance));
            double monthlyValue = calculatingBalance / 12;
            formattingNumber = String(monthlyValue);
            //Serial.println("DEBUG: monthly - " + formattingNumber);
          } else if (mainSubstate == monthlyPensionCont) {
            formattingNumber = String((*liveAccounts[liveAccountIndex]).salary * pensionContribution);
          } else {
            formattingNumber = String((*liveAccounts[liveAccountIndex]).salary);
          }
          //Serial.println("DEBUG: formattingNumber.length() = "+String(formattingNumber.length()));
          // when a double is set to a string, it automatically adds the decimal place, so we just need to work out how many leading zeros to add
          int FormattingNumberLength = formattingNumber.length();
          if (FormattingNumberLength < 8) {
            for (uint8_t x = 0; x < 8 - FormattingNumberLength; x++) {  // loop for the amount of missing leading zeros
              formattingNumber = "0" + formattingNumber;
              //Serial.println("DEBUG: formattingNumber = "+formattingNumber);
              //Serial.println("DEBUG: x = "+String(x));
            }
          }
          lcd.setCursor(8, 0);
          lcd.print(formattingNumber);  // write balance to screen

          // write employee's id
          lcd.setCursor(1, 1);
          formattingNumber = String((*liveAccounts[liveAccountIndex]).id);
          FormattingNumberLength = formattingNumber.length();
          if (FormattingNumberLength < 7) {
            for (uint8_t x = 0; x < 7 - FormattingNumberLength; x++) {  // loop for the amount of missing leading zeros
              formattingNumber = "0" + formattingNumber;
              //Serial.println("DEBUG: formattingNumber = "+formattingNumber);
              //Serial.println("DEBUG: x = "+String(x));
            }
          }
          lcd.print(formattingNumber);
          //Serial.println("DEBUG: liveAccounts[liveAccountIndex].id = " + String(liveAccounts[liveAccountIndex].id));

          // write the empoyee's title to the screen
          lcd.setCursor(9, 1);
          //Serial.println("DEBUG: title is " + liveAccounts[liveAccountIndex].title);
          lcd.print((*liveAccounts[liveAccountIndex]).title);
          /*Now check if the employee title length can set on the Arduino screen, if it can't make the title scroll*/
          //Serial.println("DEBUG: live tittle length = "+String((*liveAccounts[liveAccountIndex]).title.length()));
          //Serial.print("DEBUG: Pointer address is = ");
          //Serial.println((unsigned long)&liveAccounts[liveAccountIndex], HEX);
          //Serial.println("DEBUG: Live title is "+String((*liveAccounts[liveAccountIndex]).title));
          if (String((*liveAccounts[liveAccountIndex]).title).length() > 7) {  // check if the title is too big to fit on the screen and needs to scroll
            titleNeedToScroll = true;
            scrollingTitleIndex = 0;
            startTimeDelay = scrollTickDelay + millis();
            //Serial.println("DEBUG: Time Now: "+String(millis()));
            //Serial.println("DEBUG: Time Set: "+String(startTimeDelay));
          } else {
            titleNeedToScroll = false;
          }
        } else if (((mainSubstate == notOnPensionsAccounts) || (mainSubstate == annualPensions) || (mainSubstate == monthlyPensionCont))&&(accountTail != 0)) {  // if there are no accounts on these menus it should write "NO MATCHING ACCOUNTS", had to be done on seperate lines are it is too big to fit
          // print 'NO MATCHING ACCOUNTS'
          lcd.setCursor(0, 0);
          lcd.print(F("NO MATCHING"));
          lcd.setCursor(0, 1);
          lcd.print(F("ACCOUNTS"));
          lcd.setBacklight(7); // white
        } else {
          lcd.setBacklight(7); // white
        }

        //Serial.println("DEBUG: liveAccountsLength-" + String(liveAccountsLength));
        needToUpdateScreen = false;
        //Serial.println(F("DEBUG: Done updating screen text"));
      }

      /*If the text needs to scroll, wait a tick and slice the string so it moves by one letter every tick
        , also adds three white spaces to the title scroll
        The reason I also checked if the accounts lenngth is empty, is because if someone deletes all accounts,
        then the operation to set the boolean 'titleNeedToScroll' is not ran so it checks if there is no accounts here*/
      if ((titleNeedToScroll) && (liveAccountsLength != 0)) {
        currentMills = millis();
        if (currentMills > scrollTick + startTimeDelay) {  // if its time to move the title across
          //Serial.print("DEBUG: Pointer address is = ");
          //Serial.println((unsigned long)&liveAccounts[liveAccountIndex], HEX);
          //Serial.println("DEBUG: Live title is "+(*liveAccounts[liveAccountIndex]).title);
          //Serial.println("DEBUG: Title is - " + (*liveAccounts[liveAccountIndex]).title);
          startTimeDelay = currentMills;
          scrollingTitleIndex = scrollIndexCalculator(scrollingTitleIndex, String((*liveAccounts[liveAccountIndex]).title).length());  // calculate which letter to show
          lcd.setCursor(9, 1);
          String cutTitle = (String((*liveAccounts[liveAccountIndex]).title) + "   ").substring(scrollingTitleIndex);  // add three white space, so the user knows its the end of the word
          if (scrollingTitleIndex > String((*liveAccounts[liveAccountIndex]).title).length() - 7) {                    // if to add the front of the text when at the end of the scroll, so can see the front coming back
            cutTitle += String((*liveAccounts[liveAccountIndex]).title).substring(0, 4 - (String((*liveAccounts[liveAccountIndex]).title).length() - scrollingTitleIndex));
          }
          lcd.print(cutTitle);
          //Serial.println("DEBUG: Text scrolling is - " + cutTitle);
        }
      }

      // check for any serial commands/protocol has been entered
      if (Serial.available() > 0) {
        recvString = Serial.readString();
        //Serial.println("DEBUG: Serial readString: " + recvString);
        protocolHandler(&recvString);  // execute the command/protocol
      }

      /*Check the state of the buttons and perform their required commands*/
      if (buttonStates & BUTTON_SELECT) {
        if (!buttonStatesHistory[4]) {
          buttonStatesHistory[4] = true;
          selectPressedStart = millis();
        } else {
          if (selectPressedStart + oneSecond < millis()) {
            state = studentID;
            needToPrintSelectScreen = true;
          }
        }
      } else {
        if (buttonStatesHistory[4] = true) {
          buttonStatesHistory[4] = false;
        }
      }

      // check if the up button has been pressed and realised
      if (buttonStates & BUTTON_UP) {
        buttonStatesHistory[0] = true;
        //Serial.println("DEBUG: UP BUTTON BEING PRESSED");
      } else if (buttonStatesHistory[0]) {
        buttonStatesHistory[0] = false;
        if (liveAccountIndex > 0) {
          liveAccountIndex -= 1;
          needToUpdateScreen = true;
        }
        //Serial.println("DEBUG: UP BUTTON REALESED");
      }

      // check if the down button has been pressed and realised
      if (buttonStates & BUTTON_DOWN) {
        buttonStatesHistory[2] = true;
        //Serial.println("DEBUG: DOWN BUTTON BEING PRESSED");
      } else if (buttonStatesHistory[2]) {
        buttonStatesHistory[2] = false;
        if (liveAccountIndex < liveAccountsLength - 1) {
          liveAccountIndex += 1;
          needToUpdateScreen = true;
        }
        //Serial.println("DEBUG: DOWN BUTTON REALESED");
      }

      // check if the right button has been pressed and realised
      if (buttonStates & BUTTON_RIGHT) {
        buttonStatesHistory[1] = true;
        //Serial.println("DEBUG: RIGHT BUTTON BEING PRESSED");
      } else if (buttonStatesHistory[1]) {
        buttonStatesHistory[1] = false;
        // change HCI menu
        if (mainSubstate != monthlyPensionCont) {
          if (mainSubstate == notOnPensionsAccounts) {
            mainSubstate = allAccounts;
          } else if (mainSubstate == allAccounts) {
            mainSubstate = annualPensions;
          } else if (mainSubstate == annualPensions) {
            mainSubstate = monthlySalary;
          } else if (mainSubstate == monthlySalary) {
            mainSubstate = monthlyTax;
          } else if (mainSubstate == monthlyTax) {
            mainSubstate = monthlyPensionCont;
          }
          needToUpdateLiveAccounts = true;
          needToUpdateScreen = true;
          liveAccountIndex = 0;
        }
        //Serial.println(F("DEBUG: RIGHT BUTTON REALESED"));
        //Serial.println("DEBUG: mainSubstate = " + String(mainSubstate));
      }

      // check if the left button has been pressed and realised
      if (buttonStates & BUTTON_LEFT) {
        buttonStatesHistory[3] = true;
        //Serial.println("DEBUG: LEFT BUTTON BEING PRESSED");
      } else if (buttonStatesHistory[3]) {
        buttonStatesHistory[3] = false;
        // change HCI menu
        if (mainSubstate != notOnPensionsAccounts) {
          if (mainSubstate == allAccounts) {
            mainSubstate = notOnPensionsAccounts;
          } else if (mainSubstate == annualPensions) {
            mainSubstate = allAccounts;
          } else if (mainSubstate == monthlySalary) {
            mainSubstate = annualPensions;
          } else if (mainSubstate == monthlyTax) {
            mainSubstate = monthlySalary;
          } else if (mainSubstate == monthlyPensionCont) {
            mainSubstate = monthlyTax;
          }
          needToUpdateLiveAccounts = true;
          needToUpdateScreen = true;
          liveAccountIndex = 0;
        }
        //Serial.println(F("DEBUG: LEFT BUTTON REALESED"));
        //Serial.println("DEBUG: mainSubstate = " + String(mainSubstate));
      }

      //Serial.println("DEBUG: liveAccountIndex="+String(liveAccountIndex));

      break;
    case studentID:
      //Serial.println("DEBUG: In select phase");
      /*When the user has held the select button, write my student ID and the amount of free SRAM left,
        this is done in an if statement which is only true when the user switches to this screen, as the writing
        is only needed to be done once*/
      if (needToPrintSelectScreen) {
        lcd.setBacklight(5);
        lcd.clear();
        lcd.setCursor(0, 0);
        lcd.print(F("F420675"));
        lcd.setCursor(0, 1);
        lcd.print(String(freeMemory()));
        needToPrintSelectScreen = false;
        needToUpdateScreen = true;
      }

      /*True when the user releases the select button,
        switch back to the main state and set backlight colour to white*/
      if (!(buttonStates & BUTTON_SELECT)) {
        state = main;
        lcd.setBacklight(7);
        //Serial.println("DEBUG: switching back to main state");
      }

      if (Serial.available() > 0) {
        recvString = Serial.readString();
        //Serial.println("DEBUG: Serial readString: " + recvString);
        protocolHandler(&recvString);
      }
      break;
  }
}

// this is where the protocol recived is checked and executed
void protocolHandler(String *command) {
  //Serial.println("DEBUG: Inside protocolHandler function");
  /*Now we will take the recevied command/protocol/string and split it via the '-' character*/
  String tokens[] = { "",
                      "",
                      "",
                      "" };
  errorOccured = false;
  int head = 0;
  int tail = 1;
  int tokenIndex = 0;
  int commandLength = (*command).length();
  //Serial.println("DEBUG: Command length - " + String(commandLength));
  if (commandLength != 0) {
    while (tail <= commandLength and tokenIndex < 4) {
      if ((*command).charAt(tail) == '-') {
        tokens[tokenIndex] = (*command).substring(head, tail);
        //Serial.println("DEBUG: TOKEN: " + tokens[tokenIndex]);
        head = tail + 1;
        tail += 2;
        tokenIndex += 1;
      } else {
        tail += 1;
      }
    }

    tokens[tokenIndex] = (*command).substring(head, commandLength);
    tokens[tokenIndex].trim();  // get rid of invisable character (happened a lot during testing)
    //Serial.println("DEBUG: TOKEN: " + tokens[tokenIndex]);
    /*Now check each token and validate them then if they all meet the conditions then execute the protocol*/
    if ((tokens[0] != ADD) && (tokens[0] != PST) && (tokens[0] != GRD) && (tokens[0] != SAL) && (tokens[0] != CJT) && (tokens[0] != DEL) && (tokens[0] != ROM)) {
      errorOccured = true;
      Serial.println(F("ERROR: Invalid operation"));
    } else {
      int activeAccountIndex = fineEmployeeIDIndex(&tokens[1]);
      if (tokens[0] == ROM) {
        if ((tokens[1].length() >= 1) && (tokens[1].length() <= 10)) {
          if (!ROMactive) {
            // check inputted code if its valide then set the EEPROM code to token 1
            bool checkIfAllChar = true;
            for (uint8_t x = 0; x < tokens[1].length(); x++) {
              if (!isAlpha(tokens[1].charAt(x))) {
                checkIfAllChar = false;
                break;
              }
            }
            if (checkIfAllChar) {
              for (uint8_t x = 0; x < 11; x++) {
                EEPROM.write(ROMcode_ADDRESS + x, tokens[1].charAt(x));
              }
              ROMactive = true;
              EEPROM.write(ROMactive_ADDRESS, 1);
            } else {
              errorOccured = true;
              Serial.println(F("ERROR: Invalid ROM code must be all letters"));
            }
          } else {
            // check if the input matches the EEPROM code, if so deactivate the EEPROM
            if (ROMcode == tokens[1]) {
              ROMactive = false;
              EEPROM.write(ROMactive_ADDRESS, 0);
              //Serial.println("DEBUG: ROM active is set to false");
            } else {
              errorOccured = true;
              Serial.println(F("ERROR: ROM code doesn't match"));
            }
          }
        } else {
          errorOccured = true;
          Serial.println(F("ERROR: Invalid ROM code length"));
        }
      } else if (validateEmployeeID(&tokens[1])) {  // first check if the second token is a valid Employee ID, as all protocols have it second, we can check this first saving us doing it for each protocol
        if (tokens[0] == ADD) { // add an account
          //Serial.println("DEBUG: In Add selection");
          //Serial.println("DEBUG: validateEmployeeID = "+String(validateEmployeeID(tokens[1])));
          //Serial.println("DEBUG: validateEmployeeGrade = "+String(validateEmployeeGrade(tokens[2], 0)));
          //Serial.println("DEBUG: validateEmployeeTitle = "+String(validateEmployeeTitle(tokens[3])));
          //Serial.println("DEBUG: fineEmployeeIDIndex = "+String(fineEmployeeIDIndex(tokens[1])));
          if (activeAccountIndex == -1) {
            if ((validateEmployeeGrade(&tokens[2], 0)) && (validateEmployeeTitle(&tokens[3]))) {
              if (accountTail < accountsArrayLength) {
                //Serial.println("DEBUG: tokens[1].toInt() = " + String(strtol(tokens[1].c_str(), NULL, 10)));
                //Serial.println("DEBUG: the integer read - " +String(tokens[1].toInt()));
                accounts[accountTail].id = tokens[1].toInt();
                //Serial.println("DEBUG: the integer stored - " +String(accounts[accountTail].id));
                //Serial.println("DEBUG: accounts[accountTail].id = " + String(accounts[accountTail].id));
                accounts[accountTail].grade = tokens[2].toInt();
                tokens[3].toCharArray(accounts[accountTail].title, tokens[3].length() + 1);
                //Serial.println("DEBUG: title is stored as "+String(accounts[accountTail].title));
                accounts[accountTail].salary = 0;
                accounts[accountTail].pension = true;
                accountTail += 1;
                //Serial.println("DEBUG: account BI info "+String(accounts[accountTail-1].id) +" "+String(accounts[accountTail-1].title) +" ");
                insertionSort();
                //Serial.println("DEBUG: account AI info "+String(accounts[accountTail-1].id) +" "+String(accounts[accountTail-1].title) +" ");
                //Serial.println(F("DEBUG: New account added"));
              } else {
                errorOccured = true;
                Serial.println(F("ERROR: Has reached the maximum number of accounts"));
              }
            }
          } else {
            errorOccured = true;
            Serial.println(F("ERROR: Account ID already exist"));
          }
        } else if (tokens[0] == PST) { // change pension status 
          //Serial.println("DEBUG: In PST selection");
          //Serial.println("DEBUG: validatePension is " + String(validatePension(&tokens[2])));
          //Serial.println("DEBUG: token 3 = nothing is" + String(tokens[3] == ""));
          if (validatePension(&tokens[2])) {
            if (tokens[3] == "") {
              //Serial.println("DEBUG: valid token 2 and 3");
              if (activeAccountIndex == -1) {
                errorOccured = true;
                Serial.println(F("ERROR: Account ID doesn't exist"));
              } else {
                if (accounts[activeAccountIndex].salary != 0) {
                  if (tokens[2] == PEN) {
                    if (!accounts[activeAccountIndex].pension) {
                      accounts[activeAccountIndex].pension = true;
                    } else {
                      errorOccured = true;
                      Serial.println(F("ERROR: This account is already on a pension"));
                    }
                  } else if (tokens[2] == NPEN) {
                    if (accounts[activeAccountIndex].pension) {
                      accounts[activeAccountIndex].pension = false;
                    } else {
                      errorOccured = true;
                      Serial.println(F("ERROR: This account is already not on a pension"));
                    }
                  }
                } else {
                  errorOccured = true;
                  Serial.println(F("ERROR: Cannot set pension state when account salary is 0"));
                }
              }
            } else {
              errorOccured = true;
              Serial.println(F("ERROR: Last token excepted to be empty"));
            }
          }
        } else if (tokens[0] == GRD) { // change grade
          //Serial.println("DEBUG: In GRD selection");
          if (tokens[3] == "") {
            if (activeAccountIndex != -1) {
              if (validateEmployeeGrade(&tokens[2], accounts[activeAccountIndex].grade)) {
                accounts[activeAccountIndex].grade = tokens[2].toInt();
              }
            } else {
              errorOccured = true;
              Serial.println(F("ERROR: Account ID doesn't exist"));
            }
          } else {
            errorOccured = true;
            Serial.println(F("ERROR: Last token excepted to be empty"));
          }
        } else if (tokens[0] == SAL) { // change salary
          //Serial.println("DEBUG: IN SALARY");
          //Serial.println("DEBUG: tokens[3] == '' is " + String(tokens[3] == ""));
          if (tokens[3] == "") {
            if (validateSalary(&tokens[2])) {
              if (activeAccountIndex != -1) {
                //Serial.println("DEBUG: tokens[2] = " + tokens[2]);
                //Serial.println("DEBUG: tokens[2].toDouble() = " + String(tokens[2].toDouble(), 2));
                accounts[activeAccountIndex].salary = String(tokens[2].toDouble(), 2).toDouble();
              } else {
                errorOccured = true;
                Serial.println(F("ERROR: Account ID doesn't exist"));
              }
            }
          } else {
            errorOccured = true;
            Serial.println(F("ERROR: Last token excepted to be empty"));
          }
        } else if (tokens[0] == CJT) { // change job title
          //Serial.println("DEBUG: IN CJT selection");
          if (tokens[3] == "") {
            if (validateEmployeeTitle(&tokens[2])) {
              if (activeAccountIndex != -1) {
                //Serial.println("DEBUG: new title to be set is "+tokens[2]);
                tokens[2].toCharArray(accounts[activeAccountIndex].title, sizeof(tokens[2]));
                //accounts[activeAccountIndex].title = tokens[2];
              } else {
                errorOccured = true;
                Serial.println(F("ERROR: Account ID doesn't exist"));
              }
            }
          } else {
            errorOccured = true;
            Serial.println(F("ERROR: Last token excepted to be empty"));
          }
        } else if (tokens[0] == DEL) {  // delete an account
          //Serial.println("DEBUG: In DEL seletion");
          if ((tokens[2] == "") && (tokens[3] == "")) {
            if (activeAccountIndex != -1) {
              accounts[activeAccountIndex].id = nullValue;
              accounts[activeAccountIndex].grade = 1;
              tokens[2].toCharArray(accounts[activeAccountIndex].title, tokens[2].length() + 1);
              //accounts[activeAccountIndex].title = "";
              accounts[activeAccountIndex].pension = true;
              accounts[activeAccountIndex].salary = 0;
              insertionSort();
              accountTail -= 1;
            } else {
              errorOccured = true;
              Serial.println(F("ERROR: Account ID doesn't exist"));
            }
          } else {
            errorOccured = true;
            Serial.println(F("ERROR: Last token excepted to be empty"));
          }
        }
      }
    }
  }
  /*If no errors occured then send DONE! to the serial and save the accounts and update the screen*/
  if (!errorOccured) {
    //Serial.println("DEBUG: account 1 info "+String(accounts[accountTail-1].id) +" "+String(accounts[accountTail-1].title) +" ");
    if (ROMactive) {
      saveToEEPROM();
    }
    needToUpdateLiveAccounts = true;
    needToUpdateScreen = true;
    Serial.println(F("DONE!"));
    //Serial.println("DEBUG: account 2 info "+String(accounts[accountTail-1].id) +" "+String(accounts[accountTail-1].title) +" ");
  }
}

// find the index of the employee in the account array
int fineEmployeeIDIndex(String *idString) {
  //Serial.println("DEBUG: id String passed = " + (*idString));
  long idInt = (*idString).toInt(); // convert from string to number (long)
  //Serial.println("DEBUG: Target id = " + String(idInt));
  int indexOfAccount = -1;

  for (uint8_t x = 0; x < accountTail; x++) { // loop through accounts
    //Serial.println("DEBUG: " + String(x) + "# id = " + String(accounts[x].id) + " compared to " + String(idInt));
    if (accounts[x].id == idInt) {
      indexOfAccount = x;
      break;
    }
  }
  return indexOfAccount;
}

/*All functions starting with "validate" are used to validate all parts of the command/protocol recevied*/

bool validateEmployeeID(String *idString) {
  if (((*idString) == "") || ((*idString).length() > 7)) {  // check if its empty or not 7 llong
    errorOccured = true;
    Serial.println(F("ERROR: Not valid Employee ID"));
    return false;
  }
  for (uint8_t x = 0; x < (*idString).length(); x++) { // check all characters are numbers
    if (!isDigit((*idString).charAt(x))) {
      errorOccured = true;
      Serial.println(F("ERROR: Not valid Employee ID"));
      return false;
    }
  }
  return true;
}

bool validateEmployeeGrade(String *paygrade, int previousPaygrade) { 
  //Serial.println("DEBUG: (validateEmployeeGrade) Grade Recived: " + (*paygrade));
  //Serial.println("DEBUG: (validateEmployeeGrade) Grade Previous: "+String(previousPaygrade));
  //Serial.println("DEBUG: (validateEmployeeGrade) paygrade empty?: "+String(paygrade == ""));
  //Serial.println("DEBUG: (validateEmployeeGrade) !isDigit: "+String(!isDigit(paygrade.charAt(0))));
  //Serial.println("DEBUG: (validateEmployeeGrade) paygrade.length() != 1: "+String(paygrade.length() != 1));
  //Serial.println("DEBUG: (validateEmployeeGrade) !(paygrade.toInt() > previousPaygrade): "+String(paygrade.toInt() > previousPaygrade));
  /*Check that
  - paygrade is not empty
  - paygrade is a digit
  - that the paygrade is a single digit (unit, so one long)
  - check the new paygrade is bigger than the previous*/
  if (((*paygrade) == "") || (!isDigit((*paygrade).charAt(0))) || ((*paygrade).length() != 1) || (!((*paygrade).toInt() > previousPaygrade)) || ((*paygrade).toInt() > 9) || ((*paygrade).toInt() < 1)) {
    errorOccured = true;
    Serial.println(F("ERROR: Invlaid Employee Grade"));
    return false;
  } else {
    return true;
  }
}

bool validateEmployeeTitle(String *title) {
  //Serial.println("DEBUG: employee title being checked is - "+(*title));
  if (((*title).length() < 3) || ((*title).length() > 17)) { // check the title is between 3 and 17 characters
    errorOccured = true;
    Serial.println(F("ERROR: Not valid Employee Title length of "));
    /*
      Serial.print("DEBUG:");
      for (uint8_t x = 0;x < (*title).length();x++){
      Serial.print(" "+String(x+1)+":'"+(*title).substring(x,x+1)+"'");
      }
      Serial.println("DEBUG: The title length is "+String((*title).length())+", The title read is "+(*title));
    */
    return false;
  }
  bool validTitleChar;
  for (uint8_t x = 0; x < (*title).length(); x++) {
    char titleCharChecking = (*title).charAt(x);
    if ((!isAlpha(titleCharChecking)) && (!isDigit(titleCharChecking)) && (titleCharChecking != '_') && (titleCharChecking != '.')) { // check that it is valide characters
      errorOccured = true;
      Serial.println(F("ERROR: only a-z, A-Z, 0-9, _ and . allowed for the employee title"));
      return false;
    }
  }
  return true;
}

bool validatePension(String *pension) {
  if (((*pension) == "PEN") || ((*pension) == "NPEN")) { // check its a valide input
    return true;
  } else {
    errorOccured = true;
    Serial.println(F("ERROR: Invalid pension"));
    return false;
  }
}

bool validateSalary(String *salary) {
  if ((*salary) == "") { // check its not empty
    errorOccured = true;
    Serial.println(F("ERROR: Invalid salary value entered - empty"));
    return false;
  }
  // check there is only one decimal and the characters are numbers
  bool decimalPresent = false;
  for (uint8_t x = 0; x < (*salary).length(); x++) {
    //Serial.println("DEBUG: char at "+String(x)+" is "+salary.charAt(x));
    if (!isDigit((*salary).charAt(x))) {
      if ((*salary).charAt(x) == '.') {
        //Serial.println("DEBUG: Decimal found!");
        if (!decimalPresent) {
          decimalPresent = true;
        } else {
          errorOccured = true;
          Serial.println(F("ERROR: Invalid salary value entered - too many decimals"));
          return false;
        }
      } else {
        errorOccured = true;
        Serial.println(F("ERROR: Invalid salary value entered - only 0-9 and one decimal allowed"));
        return false;
      }
    }
  }

  double tempSalary = (*salary).toDouble(); // convert string to double
  if ((tempSalary >= 100000) || (tempSalary < 0)) { // check if the salary is within range of 0 to 100000
    errorOccured = true;
    Serial.println(F("ERROR: Invalid salary value entered - invalid range entered"));
    return false;
  }
  return true;
}

/*Sort the accounts using its id value via insertion sort*/
void insertionSort() {
  ///Serial.println("DEBUG: Sorting accounts");
  ///Serial.print("DEBUG: current front id - "+String(accounts[0].id));
  ///Serial.print("DEBUG: ");
  //for (uint8_t x = 0;x < accountsArrayLength;x++){
  //  Serial.print(String(accounts[x].id)+" ");
  //}
  //Serial.println();
  for (int x = 1; x < accountsArrayLength; x++) {
    account focus = accounts[x];
    int y = x - 1;

    while ((y >= 0) && (accounts[y].id > focus.id)) {
      accounts[y + 1] = accounts[y];
      y = y - 1;
    }
    accounts[y + 1] = focus;
  }
  //Serial.println("DEBUG: Finshed sorting accounts");
  //Serial.print("DEBUG: ");
  //for (uint8_t x = 0;x < accountsArrayLength;x++){
  //  Serial.print(String(accounts[x].id)+" ");
  //}
  //Serial.println();
}

/*Check if the EEPROM has been used by any other students and set default values if need*/
void validateEEPROM() {
  char identityRetrieved[21];
  for (uint8_t x = 0; x < 21; x++) {
    identityRetrieved[x] = EEPROM.read(x);
  }
  //Serial.println("DEBUG: In validateEEPROM");
  //Serial.println("DEBUG: EEPROM Identity is - " + String(identityRetrieved));
  if (String(identityRetrieved) == EEPROM_IDENTITY) {
    //Serial.println("DEBUG: EEPROM recognised");
    readFromEEPROM();
  } else {
    //Serial.println("DEBUG: EEPROM identity doesn't match");
    for (uint8_t x = 0; x < 21; x++) {
      EEPROM.write(x, EEPROM_IDENTITY[x]);
    }
    EEPROM.write(ROMactive_ADDRESS, 0);
    for (uint8_t x = 0; x < 11; x++) {
      EEPROM.write(ROMcode_ADDRESS + x, 0xFF);
    }
    EEPROM.put(accountTail_ADDRESS, 0);
  }
}

/*Read from the arduino EEPROM to get stored accounts*/
void readFromEEPROM() {
  //Serial.println("DEBUG: reading from EEPROM");
  //Serial.println("DEBUG: reading - " + String(ROMactive_ADDRESS));
  int tempActive = EEPROM.read(ROMactive_ADDRESS);
  if (tempActive == 0) {
    ROMactive = false;
  } else {
    ROMactive = true;
  }
  //Serial.println("DEBUG: ROMactive loaded");
  //Serial.println("DEBUG: ROM activate is set to - " + String(tempActive));
  if (ROMactive) {  // load only if previous accounts needs to be loaded
    char gettingCode[11];
    for (uint8_t x = 0; x < 11; x++) {
      gettingCode[x] = EEPROM.read(ROMcode_ADDRESS + x);
    }
    ROMcode = String(gettingCode);
    //Serial.println("DEBUG: the ROM code is - " + ROMcode);
    accountTail = EEPROM.read(accountTail_ADDRESS);
    int liveAddress = accountStruct_ADDRESS;
    if ((accountTail == -1) || (accountTail == 0xFF)) {
      accountTail = 0;
    }
    for (uint8_t x = 0; x < accountTail; x++) {
      EEPROM.get(liveAddress, accounts[x]);
      if (accounts[x].id == 0xFF) {
        accounts[x].id = nullValue;
      }
      liveAddress += sizeOfAccount;
      //Serial.println("DEBUG: " + String(x) + " - " + String(accounts[x].id));
    }
    //Serial.println("DEBUG: Found " + String(accountTail) + " accounts saved");
  }
}

/*Save all accounts to the EEPROM*/
void saveToEEPROM() {
  //Serial.println("DEBUG: S1 account info "+String(accounts[0].id) +" "+String(accounts[0].title) +" ");
  //Serial.println("DEBUG: size of account = " + String(sizeOfAccount));
  //Serial.print("DEBUG: ");
  EEPROM.put(accountTail_ADDRESS, accountTail);
  int liveAddress = accountStruct_ADDRESS;
  for (uint8_t x = 0; x < accountTail; x++) {
    //Serial.println("DEBUG: Saving account title - "+String(accounts[x].title));
    EEPROM.put(liveAddress, accounts[x]);
    //Serial.println("DEBUG: Saved account title - "+String(accounts[x].title));
    liveAddress += sizeOfAccount;
    //Serial.print(String(x) + " ");
  }
  //Serial.println();
  //Serial.println("DEBUG: accountTail = "+String(accountTail));
  //Serial.println("DEBUG: S2 account info "+String(accounts[0].id) +" "+String(accounts[0].title) +" ");
}

/*This is a debugging method to set all EEPROM values to zero*/
/*
void clearEEPROM() {
  for (uint8_t x = 0; x < 20; x++) {
    EEPROM.write(x, 0xFF);
  }
}
*/