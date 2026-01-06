/*
 * DATABASE MANAGER IMPLEMENTATION
 */

#include "db_manager.h"
#include <ctime>
#include <sstream>
#include <iomanip>
#include <random>
#include <set>

DBManager::DBManager(const string& host, const string& user, 
                     const string& password, const string& database, int port)
    : conn(nullptr), host(host), user(user), password(password), 
      database(database), port(port) {
}

DBManager::~DBManager() {
    disconnect();
}

bool DBManager::connect() {
    conn = mysql_init(nullptr);
    if (!conn) {
        cerr << "❌ MySQL init failed" << endl;
        return false;
    }
    
    if (!mysql_real_connect(conn, host.c_str(), user.c_str(), 
                           password.c_str(), database.c_str(), 
                           port, nullptr, 0)) {
        printError();
        return false;
    }
    
    // Set UTF-8 encoding
    mysql_set_character_set(conn, "utf8mb4");
    
    cout << "✓ Connected to MySQL database: " << database << endl;
    return true;
}

void DBManager::disconnect() {
    if (conn) {
        mysql_close(conn);
        conn = nullptr;
    }
}

bool DBManager::isConnected() {
    return conn != nullptr && mysql_ping(conn) == 0;
}

void DBManager::printError() {
    if (conn) {
        cerr << "❌ MySQL Error: " << mysql_error(conn) << endl;
    }
}

string DBManager::escapeString(const string& str) {
    if (!conn) return str;
    
    char* buffer = new char[str.length() * 2 + 1];
    mysql_real_escape_string(conn, buffer, str.c_str(), str.length());
    string result(buffer);
    delete[] buffer;
    return result;
}

// ===== USER OPERATIONS =====

bool DBManager::createUser(const string& username, const string& password_hash) {
    string query = "INSERT INTO users (username, password_hash) VALUES ('" +
                   escapeString(username) + "', '" + 
                   escapeString(password_hash) + "')";
    
    if (mysql_query(conn, query.c_str())) {
        printError();
        return false;
    }
    return true;
}

bool DBManager::verifyUser(const string& username, const string& password_hash) {
    string query = "SELECT user_id FROM users WHERE username='" +
                   escapeString(username) + "' AND password_hash='" +
                   escapeString(password_hash) + "'";
    
    if (mysql_query(conn, query.c_str())) {
        printError();
        return false;
    }
    
    MYSQL_RES* result = mysql_store_result(conn);
    bool exists = (mysql_num_rows(result) > 0);
    mysql_free_result(result);
    return exists;
}

int DBManager::getUserId(const string& username) {
    string query = "SELECT user_id FROM users WHERE username='" +
                   escapeString(username) + "'";
    
    if (mysql_query(conn, query.c_str())) {
        printError();
        return -1;
    }
    
    MYSQL_RES* result = mysql_store_result(conn);
    if (mysql_num_rows(result) == 0) {
        mysql_free_result(result);
        return -1;
    }
    
    MYSQL_ROW row = mysql_fetch_row(result);
    int user_id = atoi(row[0]);
    mysql_free_result(result);
    return user_id;
}

string DBManager::getUsername(int user_id) {
    string query = "SELECT username FROM users WHERE user_id=" + to_string(user_id);
    
    if (mysql_query(conn, query.c_str())) {
        printError();
        return "";
    }
    
    MYSQL_RES* result = mysql_store_result(conn);
    if (mysql_num_rows(result) == 0) {
        mysql_free_result(result);
        return "";
    }
    
    MYSQL_ROW row = mysql_fetch_row(result);
    string username = row[0];
    mysql_free_result(result);
    return username;
}

bool DBManager::setUserOnline(int user_id, bool is_online) {
    string query = "UPDATE users SET is_online=" + string(is_online ? "1" : "0") +
                   " WHERE user_id=" + to_string(user_id);
    
    if (mysql_query(conn, query.c_str())) {
        printError();
        return false;
    }
    return true;
}

bool DBManager::isUserOnline(int user_id) {
    string query = "SELECT is_online FROM users WHERE user_id=" + to_string(user_id);
    
    if (mysql_query(conn, query.c_str())) {
        printError();
        return false;
    }
    
    MYSQL_RES *result = mysql_store_result(conn);
    if (!result) return false;
    
    MYSQL_ROW row = mysql_fetch_row(result);
    bool online = (row && row[0] && string(row[0]) == "1");
    mysql_free_result(result);
    return online;
}

void DBManager::resetAllUsersOffline() {
    string query = "UPDATE users SET is_online=0";
    if (mysql_query(conn, query.c_str())) {
        printError();
    }
}

bool DBManager::updateLastLogin(int user_id) {
    string query = "UPDATE users SET last_login=NOW() WHERE user_id=" + to_string(user_id);
    
    if (mysql_query(conn, query.c_str())) {
        printError();
        return false;
    }
    return true;
}

bool DBManager::changePassword(int user_id, const string& old_password, const string& new_password) {
    // First verify old password
    string verify_query = "SELECT user_id FROM users WHERE user_id=" + to_string(user_id) +
                         " AND password_hash='" + escapeString(old_password) + "'";
    
    if (mysql_query(conn, verify_query.c_str())) {
        printError();
        return false;
    }
    
    MYSQL_RES* result = mysql_store_result(conn);
    if (mysql_num_rows(result) == 0) {
        mysql_free_result(result);
        return false;  // Old password is incorrect
    }
    mysql_free_result(result);
    
    // Update to new password
    string update_query = "UPDATE users SET password_hash='" + escapeString(new_password) +
                         "' WHERE user_id=" + to_string(user_id);
    
    if (mysql_query(conn, update_query.c_str())) {
        printError();
        return false;
    }
    return true;
}

// ===== SESSION OPERATIONS =====

string DBManager::createSession(int user_id) {
    // Generate random token
    random_device rd;
    mt19937 gen(rd());
    uniform_int_distribution<> dis(0, 15);
    const char* hex = "0123456789abcdef";
    
    string token;
    for (int i = 0; i < 64; i++) {
        token += hex[dis(gen)];
    }
    
    // Delete old sessions for this user
    string del_query = "DELETE FROM sessions WHERE user_id=" + to_string(user_id);
    mysql_query(conn, del_query.c_str());
    
    // Create new session (expires in 24 hours)
    string query = "INSERT INTO sessions (user_id, token, expires_at) VALUES (" +
                   to_string(user_id) + ", '" + token + "', DATE_ADD(NOW(), INTERVAL 24 HOUR))";
    
    if (mysql_query(conn, query.c_str())) {
        printError();
        return "";
    }
    
    return token;
}

bool DBManager::verifyToken(const string& token, int& user_id) {
    string query = "SELECT user_id FROM sessions WHERE token='" +
                   escapeString(token) + "' AND expires_at > NOW()";
    
    if (mysql_query(conn, query.c_str())) {
        printError();
        return false;
    }
    
    MYSQL_RES* result = mysql_store_result(conn);
    if (mysql_num_rows(result) == 0) {
        mysql_free_result(result);
        return false;
    }
    
    MYSQL_ROW row = mysql_fetch_row(result);
    user_id = atoi(row[0]);
    mysql_free_result(result);
    return true;
}

bool DBManager::deleteSession(const string& token) {
    string query = "DELETE FROM sessions WHERE token='" + escapeString(token) + "'";
    
    if (mysql_query(conn, query.c_str())) {
        printError();
        return false;
    }
    return true;
}

void DBManager::cleanExpiredSessions() {
    mysql_query(conn, "DELETE FROM sessions WHERE expires_at < NOW()");
}

// ===== FRIENDSHIP OPERATIONS =====

bool DBManager::sendFriendRequest(int requester_id, int target_user_id) {
    // Ensure user_id1 < user_id2 for consistency
    int user_id1 = min(requester_id, target_user_id);
    int user_id2 = max(requester_id, target_user_id);
    
    string query = "INSERT INTO friendships (user_id1, user_id2, requester_id, status) VALUES (" +
                   to_string(user_id1) + ", " + to_string(user_id2) + ", " +
                   to_string(requester_id) + ", 'pending')";
    
    if (mysql_query(conn, query.c_str())) {
        printError();
        return false;
    }
    return true;
}

bool DBManager::acceptFriendRequest(int user_id1, int user_id2) {
    int uid1 = min(user_id1, user_id2);
    int uid2 = max(user_id1, user_id2);
    
    string query = "UPDATE friendships SET status='accepted' WHERE user_id1=" +
                   to_string(uid1) + " AND user_id2=" + to_string(uid2);
    
    if (mysql_query(conn, query.c_str())) {
        printError();
        return false;
    }
    return true;
}

bool DBManager::rejectFriendRequest(int user_id1, int user_id2) {
    int uid1 = min(user_id1, user_id2);
    int uid2 = max(user_id1, user_id2);
    
    string query = "DELETE FROM friendships WHERE user_id1=" +
                   to_string(uid1) + " AND user_id2=" + to_string(uid2);
    
    if (mysql_query(conn, query.c_str())) {
        printError();
        return false;
    }
    return true;
}

vector<string> DBManager::getFriends(int user_id) {
    // Query trực tiếp từ friendships table thay vì dùng view bị lỗi
    string query = "SELECT u2.username FROM friendships f "
                   "JOIN users u2 ON f.user_id2 = u2.user_id "
                   "WHERE f.user_id1 = " + to_string(user_id) + " AND f.status = 'accepted' "
                   "UNION "
                   "SELECT u1.username FROM friendships f "
                   "JOIN users u1 ON f.user_id1 = u1.user_id "
                   "WHERE f.user_id2 = " + to_string(user_id) + " AND f.status = 'accepted'";
    
    vector<string> friends;
    if (mysql_query(conn, query.c_str())) {
        printError();
        return friends;
    }
    
    MYSQL_RES* result = mysql_store_result(conn);
    MYSQL_ROW row;
    while ((row = mysql_fetch_row(result))) {
        friends.push_back(row[0]);
    }
    mysql_free_result(result);
    return friends;
}

vector<string> DBManager::getOnlineFriends(int user_id) {
    string query = "SELECT CASE WHEN f.user_id1=" + to_string(user_id) + 
                   " THEN u2.username ELSE u1.username END AS friend_username "
                   "FROM friendships f "
                   "JOIN users u1 ON f.user_id1=u1.user_id "
                   "JOIN users u2 ON f.user_id2=u2.user_id "
                   "WHERE (f.user_id1=" + to_string(user_id) + " OR f.user_id2=" + to_string(user_id) + ") "
                   "AND f.status='accepted' "
                   "AND (CASE WHEN f.user_id1=" + to_string(user_id) + " THEN u2.is_online ELSE u1.is_online END)=1";
    
    vector<string> friends;
    if (mysql_query(conn, query.c_str())) {
        printError();
        return friends;
    }
    
    MYSQL_RES* result = mysql_store_result(conn);
    MYSQL_ROW row;
    while ((row = mysql_fetch_row(result))) {
        friends.push_back(row[0]);
    }
    mysql_free_result(result);
    return friends;
}

vector<string> DBManager::getPendingFriendRequests(int user_id) {
    string query = "SELECT u.username FROM friendships f "
                   "JOIN users u ON f.requester_id=u.user_id "
                   "WHERE (f.user_id1=" + to_string(user_id) + " OR f.user_id2=" + to_string(user_id) + ") "
                   "AND f.requester_id!=" + to_string(user_id) + " "
                   "AND f.status='pending'";
    
    vector<string> requests;
    if (mysql_query(conn, query.c_str())) {
        printError();
        return requests;
    }
    
    MYSQL_RES* result = mysql_store_result(conn);
    MYSQL_ROW row;
    while ((row = mysql_fetch_row(result))) {
        requests.push_back(row[0]);
    }
    mysql_free_result(result);
    return requests;
}

bool DBManager::areFriends(int user_id1, int user_id2) {
    int uid1 = min(user_id1, user_id2);
    int uid2 = max(user_id1, user_id2);
    
    string query = "SELECT 1 FROM friendships WHERE user_id1=" + to_string(uid1) +
                   " AND user_id2=" + to_string(uid2) + " AND status='accepted'";
    
    if (mysql_query(conn, query.c_str())) {
        printError();
        return false;
    }
    
    MYSQL_RES* result = mysql_store_result(conn);
    bool friends = (mysql_num_rows(result) > 0);
    mysql_free_result(result);
    return friends;
}

// ===== GROUP OPERATIONS =====

int DBManager::createGroup(const string& group_name, int creator_id) {
    string query = "INSERT INTO `groups` (group_name, creator_id) VALUES ('" +
                   escapeString(group_name) + "', " + to_string(creator_id) + ")";
    
    if (mysql_query(conn, query.c_str())) {
        printError();
        return -1;
    }
    
    int group_id = mysql_insert_id(conn);
    
    // Add creator as admin
    addGroupMember(group_id, creator_id, "admin");
    
    return group_id;
}

bool DBManager::addGroupMember(int group_id, int user_id, const string& role) {
    string query = "INSERT INTO group_members (group_id, user_id, role) VALUES (" +
                   to_string(group_id) + ", " + to_string(user_id) + ", '" + role + "')";
    
    if (mysql_query(conn, query.c_str())) {
        printError();
        return false;
    }
    return true;
}

bool DBManager::removeGroupMember(int group_id, int user_id) {
    string query = "DELETE FROM group_members WHERE group_id=" + to_string(group_id) +
                   " AND user_id=" + to_string(user_id);
    
    if (mysql_query(conn, query.c_str())) {
        printError();
        return false;
    }
    return true;
}

bool DBManager::deleteGroup(int group_id) {
    // Xóa tất cả members trước (nếu còn)
    string query1 = "DELETE FROM group_members WHERE group_id=" + to_string(group_id);
    mysql_query(conn, query1.c_str());
    
    // Xóa tin nhắn trong nhóm
    string query2 = "DELETE FROM group_messages WHERE group_id=" + to_string(group_id);
    mysql_query(conn, query2.c_str());
    
    // Xóa nhóm
    string query3 = "DELETE FROM `groups` WHERE group_id=" + to_string(group_id);
    if (mysql_query(conn, query3.c_str())) {
        printError();
        return false;
    }
    return true;
}

bool DBManager::isGroupMember(int group_id, int user_id) {
    string query = "SELECT 1 FROM group_members WHERE group_id=" + to_string(group_id) +
                   " AND user_id=" + to_string(user_id);
    
    if (mysql_query(conn, query.c_str())) {
        printError();
        return false;
    }
    
    MYSQL_RES* result = mysql_store_result(conn);
    bool is_member = (mysql_num_rows(result) > 0);
    mysql_free_result(result);
    return is_member;
}

vector<int> DBManager::getGroupMembers(int group_id) {
    string query = "SELECT user_id FROM group_members WHERE group_id=" + to_string(group_id);
    
    vector<int> members;
    if (mysql_query(conn, query.c_str())) {
        printError();
        return members;
    }
    
    MYSQL_RES* result = mysql_store_result(conn);
    MYSQL_ROW row;
    while ((row = mysql_fetch_row(result))) {
        members.push_back(atoi(row[0]));
    }
    mysql_free_result(result);
    return members;
}

vector<map<string, string>> DBManager::getUserGroups(int user_id) {
    string query = "SELECT g.group_id, g.group_name FROM `groups` g "
                   "JOIN group_members gm ON g.group_id=gm.group_id "
                   "WHERE gm.user_id=" + to_string(user_id);
    
    vector<map<string, string>> groups;
    if (mysql_query(conn, query.c_str())) {
        printError();
        return groups;
    }
    
    MYSQL_RES* result = mysql_store_result(conn);
    MYSQL_ROW row;
    while ((row = mysql_fetch_row(result))) {
        map<string, string> group;
        group["group_id"] = row[0];
        group["group_name"] = row[1];
        groups.push_back(group);
    }
    mysql_free_result(result);
    return groups;
}

string DBManager::getGroupName(int group_id) {
    string query = "SELECT group_name FROM `groups` WHERE group_id=" + to_string(group_id);
    
    if (mysql_query(conn, query.c_str())) {
        printError();
        return "";
    }
    
    MYSQL_RES* result = mysql_store_result(conn);
    if (mysql_num_rows(result) == 0) {
        mysql_free_result(result);
        return "";
    }
    
    MYSQL_ROW row = mysql_fetch_row(result);
    string name = row[0];
    mysql_free_result(result);
    return name;
}

// ===== MESSAGE OPERATIONS =====

bool DBManager::savePrivateMessage(int from_user_id, int to_user_id, const string& message) {
    string query = "INSERT INTO private_messages (from_user_id, to_user_id, message_text) VALUES (" +
                   to_string(from_user_id) + ", " + to_string(to_user_id) + ", '" +
                   escapeString(message) + "')";
    
    if (mysql_query(conn, query.c_str())) {
        printError();
        return false;
    }
    return true;
}

bool DBManager::saveGroupMessage(int group_id, int from_user_id, const string& message) {
    string query = "INSERT INTO group_messages (group_id, from_user_id, message_text) VALUES (" +
                   to_string(group_id) + ", " + to_string(from_user_id) + ", '" +
                   escapeString(message) + "')";
    
    if (mysql_query(conn, query.c_str())) {
        printError();
        return false;
    }
    return true;
}

vector<map<string, string>> DBManager::getPrivateMessages(int user_id1, int user_id2, int limit, int offset) {
    string query = "SELECT m.message_id, u.username AS from_username, m.message_text, m.sent_at, m.is_read "
                   "FROM private_messages m "
                   "JOIN users u ON m.from_user_id=u.user_id "
                   "WHERE (m.from_user_id=" + to_string(user_id1) + " AND m.to_user_id=" + to_string(user_id2) + ") "
                   "OR (m.from_user_id=" + to_string(user_id2) + " AND m.to_user_id=" + to_string(user_id1) + ") "
                   "ORDER BY m.sent_at DESC LIMIT " + to_string(limit) + " OFFSET " + to_string(offset);
    
    vector<map<string, string>> messages;
    if (mysql_query(conn, query.c_str())) {
        printError();
        return messages;
    }
    
    MYSQL_RES* result = mysql_store_result(conn);
    MYSQL_ROW row;
    while ((row = mysql_fetch_row(result))) {
        map<string, string> msg;
        msg["message_id"] = row[0];
        msg["from_username"] = row[1];
        msg["message_text"] = row[2];
        msg["sent_at"] = row[3];
        msg["is_read"] = row[4] ? row[4] : "0";
        messages.push_back(msg);
    }
    mysql_free_result(result);
    return messages;
}

int DBManager::getPrivateMessageCount(int user_id1, int user_id2) {
    string query = "SELECT COUNT(*) FROM private_messages "
                   "WHERE (from_user_id=" + to_string(user_id1) + " AND to_user_id=" + to_string(user_id2) + ") "
                   "OR (from_user_id=" + to_string(user_id2) + " AND to_user_id=" + to_string(user_id1) + ")";
    
    if (mysql_query(conn, query.c_str())) {
        printError();
        return 0;
    }
    
    MYSQL_RES* result = mysql_store_result(conn);
    MYSQL_ROW row = mysql_fetch_row(result);
    int count = row ? atoi(row[0]) : 0;
    mysql_free_result(result);
    return count;
}

vector<map<string, string>> DBManager::getGroupMessages(int group_id, int limit, int offset) {
    string query = "SELECT m.message_id, u.username AS from_username, m.message_text, m.sent_at "
                   "FROM group_messages m "
                   "JOIN users u ON m.from_user_id=u.user_id "
                   "WHERE m.group_id=" + to_string(group_id) + " "
                   "ORDER BY m.sent_at DESC LIMIT " + to_string(limit) + " OFFSET " + to_string(offset);
    
    vector<map<string, string>> messages;
    if (mysql_query(conn, query.c_str())) {
        printError();
        return messages;
    }
    
    MYSQL_RES* result = mysql_store_result(conn);
    MYSQL_ROW row;
    while ((row = mysql_fetch_row(result))) {
        map<string, string> msg;
        msg["message_id"] = row[0];
        msg["from_username"] = row[1];
        msg["message_text"] = row[2];
        msg["sent_at"] = row[3];
        messages.push_back(msg);
    }
    mysql_free_result(result);
    return messages;
}

int DBManager::getGroupMessageCount(int group_id) {
    string query = "SELECT COUNT(*) FROM group_messages WHERE group_id=" + to_string(group_id);
    
    if (mysql_query(conn, query.c_str())) {
        printError();
        return 0;
    }
    
    MYSQL_RES* result = mysql_store_result(conn);
    MYSQL_ROW row = mysql_fetch_row(result);
    int count = row ? atoi(row[0]) : 0;
    mysql_free_result(result);
    return count;
}

bool DBManager::markMessageAsRead(int message_id) {
    string query = "UPDATE private_messages SET is_read=1 WHERE message_id=" + to_string(message_id);
    
    if (mysql_query(conn, query.c_str())) {
        printError();
        return false;
    }
    return true;
}

bool DBManager::markAllMessagesAsRead(int from_user_id, int to_user_id) {
    // Mark all unread messages from sender to receiver as read
    string query = "UPDATE private_messages SET is_read=1 WHERE from_user_id=" + 
                   to_string(from_user_id) + " AND to_user_id=" + to_string(to_user_id) + 
                   " AND is_read=0";
    
    if (mysql_query(conn, query.c_str())) {
        printError();
        return false;
    }
    return mysql_affected_rows(conn) > 0;
}

vector<int> DBManager::getUnreadMessageSenders(int user_id) {
    vector<int> senders;
    string query = "SELECT DISTINCT from_user_id FROM private_messages WHERE to_user_id=" + 
                   to_string(user_id) + " AND is_read=0";
    
    if (mysql_query(conn, query.c_str())) {
        printError();
        return senders;
    }
    
    MYSQL_RES* result = mysql_store_result(conn);
    MYSQL_ROW row;
    while ((row = mysql_fetch_row(result))) {
        senders.push_back(atoi(row[0]));
    }
    mysql_free_result(result);
    return senders;
}

// ===== POLL OPERATIONS =====

int DBManager::createGroupPoll(int group_id, int creator_id, const string& question,
                               const vector<string>& options, int duration_seconds) {
    if (options.empty()) {
        return -1;
    }

    if (duration_seconds < 60) {
        duration_seconds = 60;
    }

    string escaped_question = escapeString(question);
    string query = "INSERT INTO group_polls (group_id, creator_id, question, closes_at) VALUES (" +
                   to_string(group_id) + ", " + to_string(creator_id) + ", '" + escaped_question +
                   "', DATE_ADD(NOW(), INTERVAL " + to_string(duration_seconds) + " SECOND))";
    
    if (mysql_query(conn, query.c_str())) {
        printError();
        return -1;
    }

    int poll_id = mysql_insert_id(conn);

    for (const string& option : options) {
        string trimmed = option;
        if (trimmed.empty()) {
            continue;
        }
        string option_query = "INSERT INTO group_poll_options (poll_id, option_text) VALUES (" +
                              to_string(poll_id) + ", '" + escapeString(trimmed) + "')";
        if (mysql_query(conn, option_query.c_str())) {
            printError();
            string cleanup_votes = "DELETE FROM group_poll_options WHERE poll_id=" + to_string(poll_id);
            mysql_query(conn, cleanup_votes.c_str());
            string cleanup_poll = "DELETE FROM group_polls WHERE poll_id=" + to_string(poll_id);
            mysql_query(conn, cleanup_poll.c_str());
            return -1;
        }
    }

    return poll_id;
}

bool DBManager::addPollVotes(int poll_id, int user_id, const vector<int>& option_ids, string& error_message) {
    if (option_ids.empty()) {
        error_message = "Bạn cần chọn ít nhất một đáp án.";
        return false;
    }

    string poll_query = "SELECT group_id, is_closed, (closes_at <= NOW()) AS expired FROM group_polls WHERE poll_id=" +
                        to_string(poll_id);
    if (mysql_query(conn, poll_query.c_str())) {
        printError();
        error_message = "Không thể kiểm tra poll.";
        return false;
    }

    MYSQL_RES* poll_res = mysql_store_result(conn);
    if (!poll_res || mysql_num_rows(poll_res) == 0) {
        if (poll_res) mysql_free_result(poll_res);
        error_message = "Poll không tồn tại.";
        return false;
    }

    MYSQL_ROW poll_row = mysql_fetch_row(poll_res);
    bool is_closed = poll_row[1] && string(poll_row[1]) == "1";
    bool is_expired = poll_row[2] && string(poll_row[2]) == "1";
    mysql_free_result(poll_res);

    if (is_expired) {
        string close_query = "UPDATE group_polls SET is_closed=1 WHERE poll_id=" + to_string(poll_id);
        mysql_query(conn, close_query.c_str());
        error_message = "Poll đã đóng.";
        return false;
    }

    if (is_closed) {
        error_message = "Poll đã đóng.";
        return false;
    }

    set<int> unique_ids(option_ids.begin(), option_ids.end());
    vector<int> final_ids(unique_ids.begin(), unique_ids.end());

    string in_clause = "(";
    for (size_t i = 0; i < final_ids.size(); ++i) {
        if (i > 0) in_clause += ",";
        in_clause += to_string(final_ids[i]);
    }
    in_clause += ")";

    string option_query = "SELECT COUNT(*) FROM group_poll_options WHERE poll_id=" + to_string(poll_id) +
                          " AND option_id IN " + in_clause;
    if (mysql_query(conn, option_query.c_str())) {
        printError();
        error_message = "Không thể kiểm tra đáp án.";
        return false;
    }

    MYSQL_RES* opt_res = mysql_store_result(conn);
    MYSQL_ROW opt_row = mysql_fetch_row(opt_res);
    int count = opt_row && opt_row[0] ? atoi(opt_row[0]) : 0;
    mysql_free_result(opt_res);

    if (count != static_cast<int>(final_ids.size())) {
        error_message = "Tồn tại đáp án không hợp lệ.";
        return false;
    }

    string delete_query = "DELETE FROM group_poll_votes WHERE poll_id=" + to_string(poll_id) +
                          " AND user_id=" + to_string(user_id);
    if (mysql_query(conn, delete_query.c_str())) {
        printError();
        error_message = "Không thể cập nhật lựa chọn.";
        return false;
    }

    for (int option_id : final_ids) {
        string insert_query = "INSERT INTO group_poll_votes (poll_id, option_id, user_id) VALUES (" +
                              to_string(poll_id) + ", " + to_string(option_id) + ", " +
                              to_string(user_id) + ")";
        if (mysql_query(conn, insert_query.c_str())) {
            printError();
            error_message = "Không thể lưu lựa chọn.";
            return false;
        }
    }

    return true;
}

map<string, string> DBManager::getPollMeta(int poll_id) {
    map<string, string> meta;
    string query = "SELECT poll_id, group_id, creator_id, question, closes_at, is_closed FROM group_polls WHERE poll_id=" +
                   to_string(poll_id);
    if (mysql_query(conn, query.c_str())) {
        printError();
        return meta;
    }

    MYSQL_RES* result = mysql_store_result(conn);
    if (!result || mysql_num_rows(result) == 0) {
        if (result) mysql_free_result(result);
        return meta;
    }

    MYSQL_ROW row = mysql_fetch_row(result);
    meta["poll_id"] = row[0];
    meta["group_id"] = row[1];
    meta["creator_id"] = row[2];
    meta["question"] = row[3] ? row[3] : "";
    meta["closes_at"] = row[4] ? row[4] : "";
    meta["is_closed"] = row[5] ? row[5] : "0";
    mysql_free_result(result);
    return meta;
}

vector<map<string, string>> DBManager::getPollResults(int poll_id, bool include_voters) {
    vector<map<string, string>> results;
    string query = "SELECT o.option_id, o.option_text, COUNT(v.vote_id) AS vote_count "
                   "FROM group_poll_options o "
                   "LEFT JOIN group_poll_votes v ON o.option_id=v.option_id "
                   "WHERE o.poll_id=" + to_string(poll_id) + " GROUP BY o.option_id ORDER BY o.option_id";

    if (mysql_query(conn, query.c_str())) {
        printError();
        return results;
    }

    MYSQL_RES* result = mysql_store_result(conn);
    MYSQL_ROW row;
    while (result && (row = mysql_fetch_row(result))) {
        map<string, string> option;
        option["option_id"] = row[0];
        option["option_text"] = row[1] ? row[1] : "";
        option["vote_count"] = row[2] ? row[2] : "0";

        if (include_voters) {
            string voters_query = "SELECT u.username FROM group_poll_votes v "
                                  "JOIN users u ON v.user_id=u.user_id "
                                  "WHERE v.poll_id=" + to_string(poll_id) + " AND v.option_id=" + row[0] +
                                  " ORDER BY u.username";
            if (mysql_query(conn, voters_query.c_str()) == 0) {
                MYSQL_RES* voters_res = mysql_store_result(conn);
                MYSQL_ROW voter_row;
                string voters_list;
                bool first = true;
                while (voters_res && (voter_row = mysql_fetch_row(voters_res))) {
                    if (!first) voters_list += "|";
                    voters_list += voter_row[0];
                    first = false;
                }
                if (voters_res) mysql_free_result(voters_res);
                option["voters"] = voters_list;
            } else {
                printError();
                option["voters"] = "";
            }
        }

        results.push_back(option);
    }
    if (result) mysql_free_result(result);
    return results;
}

bool DBManager::pollBelongsToGroup(int poll_id, int group_id) {
    string query = "SELECT 1 FROM group_polls WHERE poll_id=" + to_string(poll_id) +
                   " AND group_id=" + to_string(group_id);
    if (mysql_query(conn, query.c_str())) {
        printError();
        return false;
    }
    MYSQL_RES* result = mysql_store_result(conn);
    bool exists = result && mysql_num_rows(result) > 0;
    if (result) mysql_free_result(result);
    return exists;
}

void DBManager::closeExpiredPolls() {
    string query = "UPDATE group_polls SET is_closed=1 WHERE is_closed=0 AND closes_at <= NOW()";
    if (mysql_query(conn, query.c_str())) {
        printError();
    }
}

// ===== ALL GROUPS AND USERS =====

vector<map<string, string>> DBManager::getAllGroups() {
    string query = "SELECT g.group_id, g.group_name, g.creator_id, "
                   "(SELECT COUNT(*) FROM group_members WHERE group_id=g.group_id) as member_count "
                   "FROM `groups` g ORDER BY group_name";
    
    vector<map<string, string>> groups;
    if (mysql_query(conn, query.c_str())) {
        printError();
        return groups;
    }
    
    MYSQL_RES* result = mysql_store_result(conn);
    MYSQL_ROW row;
    while ((row = mysql_fetch_row(result))) {
        map<string, string> group;
        group["group_id"] = row[0];
        group["group_name"] = row[1];
        group["creator_id"] = row[2];
        group["member_count"] = row[3];
        groups.push_back(group);
    }
    mysql_free_result(result);
    return groups;
}

vector<map<string, string>> DBManager::getAllUsers() {
    string query = "SELECT user_id, username, is_online FROM users ORDER BY username";
    
    vector<map<string, string>> users;
    if (mysql_query(conn, query.c_str())) {
        printError();
        return users;
    }
    
    MYSQL_RES* result = mysql_store_result(conn);
    MYSQL_ROW row;
    while ((row = mysql_fetch_row(result))) {
        map<string, string> user;
        user["user_id"] = row[0];
        user["username"] = row[1];
        user["is_online"] = row[2];
        users.push_back(user);
    }
    mysql_free_result(result);
    return users;
}
